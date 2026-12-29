// app/lab_camera.cpp - the camera on the circuit lab's sheet: what stands before it, drawing on that with the mouse, pictures
// from files; and the windows in which programs show pictures (cv2.imshow, picamera2's previews).
#include "lab_pen.hpp"

#include "../circuit/camera.hpp"
#include "../circuit/windows.hpp"

namespace dpapp {

namespace {

constexpr float kWide = 10.0f, kMiddle = -0.1f;  // of the picture, in steps: half of its width, and where its middle is
constexpr int   kLoaded = 1600;                  // dots across, or down: a larger photo is made smaller when it is loaded

bool drawsOn(const ckt::Part& p) { return p.is == ckt::Is::Camera && p.get("scene") < 0.5; }
bool showsFile(const ckt::Part& p) { return p.is == ckt::Is::Camera && std::lround(p.get("scene")) == 1; }

const ckt::Retina& retinaOf(const ckt::Part& p) {
    const std::vector<ckt::Retina>& all = ckt::sensors();
    return all[static_cast<size_t>(std::clamp(static_cast<int>(p.get("camera")), 0, static_cast<int>(all.size()) - 1))];
}
float highOf(const ckt::Part& p) {  // half of its height
    const ckt::Retina& s = retinaOf(p);
    return kWide * static_cast<float>(s.h) / static_cast<float>(s.w);
}

// Any picture that Windows can read, not larger than kLoaded, and the right way up.
bool loadPhoto(const std::wstring& path, ckt::Picture& to) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // (once is enough; again is harmless)
    IWICImagingFactory*    wic    = nullptr;
    IWICBitmapDecoder*     file   = nullptr;
    IWICBitmapFrameDecode* frame  = nullptr;
    IWICMetadataQueryReader* says = nullptr;
    IWICBitmapFlipRotator* turned = nullptr;
    IWICBitmapScaler*      scaled = nullptr;
    IWICFormatConverter*   dots   = nullptr;
    UINT                   w = 0, h = 0;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
              SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &file)) && SUCCEEDED(file->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 &&
              h > 0;
    // A phone held upright writes the picture lying down, and beside it how to turn it.
    WICBitmapTransformOptions how = WICBitmapTransformRotate0;
    if (ok && SUCCEEDED(frame->GetMetadataQueryReader(&says)))
        for (const wchar_t* where : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {
            PROPVARIANT v;
            PropVariantInit(&v);
            if (SUCCEEDED(says->GetMetadataByName(where, &v)) && v.vt == VT_UI2)
                how = v.uiVal == 3 ? WICBitmapTransformRotate180 : v.uiVal == 6 ? WICBitmapTransformRotate90 : v.uiVal == 8 ? WICBitmapTransformRotate270 : WICBitmapTransformRotate0;
            PropVariantClear(&v);
        }
    const double by = std::min(1.0, static_cast<double>(kLoaded) / std::max({w, h, 1u}));
    const UINT   sw = std::max(1u, static_cast<UINT>(std::lround(w * by))), sh = std::max(1u, static_cast<UINT>(std::lround(h * by)));
    const bool   lies = how == WICBitmapTransformRotate90 || how == WICBitmapTransformRotate270;
    // (Transparent dots lie on white: the converter alone would make them black.)
    ok = ok && SUCCEEDED(wic->CreateBitmapScaler(&scaled)) && SUCCEEDED(scaled->Initialize(frame, sw, sh, WICBitmapInterpolationModeFant)) && SUCCEEDED(wic->CreateFormatConverter(&dots)) &&
         SUCCEEDED(dots->Initialize(scaled, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(wic->CreateBitmapFlipRotator(&turned)) &&
         SUCCEEDED(turned->Initialize(dots, how));
    if (ok) {
        const UINT        tw = lies ? sh : sw, th = lies ? sw : sh;
        std::vector<BYTE> all(static_cast<size_t>(tw) * th * 4);
        // (A turned picture is read much quicker from memory than row by row out of a compressed file.)
        IWICBitmap* held = nullptr;
        ok = SUCCEEDED(wic->CreateBitmapFromSource(turned, WICBitmapCacheOnLoad, &held)) && SUCCEEDED(held->CopyPixels(nullptr, tw * 4, static_cast<UINT>(all.size()), all.data()));
        safeRelease(held);
        if (ok) {
            to = ckt::Picture(static_cast<int>(tw), static_cast<int>(th), 3);
            for (size_t k = 0; k < static_cast<size_t>(tw) * th; ++k)
                for (size_t c = 0; c < 3; ++c) to.dots[3 * k + c] = static_cast<unsigned char>(std::min(255, all[4 * k + 2 - c] + 255 - all[4 * k + 3]));
        }
    }
    safeRelease(says), safeRelease(turned), safeRelease(dots), safeRelease(scaled), safeRelease(frame), safeRelease(file), safeRelease(wic);
    return ok;
}

}  // namespace

// The graphics card gets a picture. False: it cannot take it.
bool Lab::keepPicture(Shown& q, const ckt::Picture& p) {
    const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(p.w), static_cast<UINT32>(p.h));
    pixels_.resize(static_cast<size_t>(p.w) * static_cast<size_t>(p.h));
    const unsigned char* in = p.dots.data();
    if (p.each == 1)
        for (uint32_t& to : pixels_) to = 0xFF000000u | *in++ * 0x010101u;
    else
        for (uint32_t& to : pixels_) to = 0xFF000000u | static_cast<uint32_t>(in[0]) << 16 | static_cast<uint32_t>(in[1]) << 8 | in[2], in += p.each;
    if (q.bitmap) {
        const D2D1_SIZE_U has = q.bitmap->GetPixelSize();
        if (has.width != size.width || has.height != size.height) safeRelease(q.bitmap);
    }
    if (q.bitmap) {
        q.bitmap->CopyFromMemory(nullptr, pixels_.data(), size.width * 4);
    } else {
        const D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(static_cast<ID2D1RenderTarget*>(a_.dc_)->CreateBitmap(size, pixels_.data(), size.width * 4, bp, &q.bitmap))) return q.bitmap = nullptr, false;
    }
    q.version = ++screenCount_;
    return true;
}

// ---- The camera ------------------------------------------------------------------------------------------------------------
void Lab::drawCamera(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny) {
    const auto         paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const ckt::Kind&   k     = p.kind();
    const ckt::Retina& s     = retinaOf(p);
    ckt::Camera*       cam   = live >= 0 ? live_.camera(live) : nullptr;
    const float        high  = highOf(p), x0 = -kWide, x1 = kWide, y0 = kMiddle - high, y1 = kMiddle + high;
    const Colour       white = paint(0xFFFFFF, 0.92f), soft = paint(0xFFFFFF, 0.6f);
    // Its board, with the connector for the ribbon, and its lens.
    pen.box(k.x0, k.y0, k.x1, k.y1, 6.0f, paint(s.ribbon ? 0x14603A : 0x1B1F25), paint(theme::light ? 0x2A3138 : 0x5C6773, 0.9f), 1.2f);
    if (live < 0 || live_.nets().loose[static_cast<size_t>(live)][0]) pen.line(0.0f, -11.0f, 0.0f, k.y0, paint(theme::kFaint, 0.55f), 1.3f);
    else ribbon({pen.at(0.0f, -11.0f), pen.at(0.0f, k.y0)}, alpha);
    pen.box(-1.5f, k.y0 - 0.35f, 1.5f, k.y0 + 0.5f, 1.0f, paint(0xE9ECEF), paint(0x8C959F), 1.0f);
    pen.box(-1.5f, k.y0 + 0.2f, 1.5f, k.y0 + 0.5f, 0.5f, paint(0x22272E), paint(0x22272E), 0.6f);
    if (tiny && p.text.empty() && p.files.all().empty()) {  // on a tile: a camera, not what it sees
        pen.disc(0.0f, -0.3f, 6.6f, paint(0x0D1014)), pen.ring(0.0f, -0.3f, 6.6f, paint(0x6B747F), 1.4f);
        pen.disc(0.0f, -0.3f, 4.6f, paint(0x1C2A3A)), pen.disc(0.0f, -0.3f, 3.1f, paint(0x2E5B8A)), pen.disc(0.0f, -0.3f, 1.7f, paint(0x0A0C10));
        pen.disc(-1.7f, -2.0f, 0.95f, paint(0xFFFFFF, 0.75f)), pen.disc(1.5f, 1.4f, 0.45f, paint(0xFFFFFF, 0.35f));
        for (float x : {k.x0 + 1.6f, k.x1 - 1.6f})
            for (float y : {k.y0 + 1.6f, k.y1 - 1.6f}) pen.disc(x, y, 0.75f, paint(0xD0A85C)), pen.disc(x, y, 0.4f, paint(0x0A0C0F));
        return;
    }
    pen.disc(-9.3f, -8.75f, 0.72f, paint(0x0D1014)), pen.ring(-9.3f, -8.75f, 0.72f, paint(0x8C959F), 1.0f);
    pen.disc(-9.3f, -8.75f, 0.42f, paint(0x2E5B8A)), pen.disc(-9.45f, -8.92f, 0.13f, paint(0xFFFFFF, 0.8f));
    a_.fillRect(pen.boxAt(x0 - 0.12f, y0 - 0.12f, x1 + 0.12f, y1 + 0.12f), paint(0x0A0C0F));
    const std::uint32_t paper = drawsOn(p) ? 0xEEEEEC : showsFile(p) ? 0x5E646B : 0xD9DDE1;
    if (!cam || tiny) {  // it is not at work: the paper with what is drawn on it
        a_.fillRect(pen.boxAt(x0, y0, x1, y1), paint(paper));
        const float all = 2.0f * high / 1000.0f;
        if (drawsOn(p)) {
            for (const ckt::Stroke& t : ckt::strokesOf(p.text)) {
                const Colour c = paint(ckt::kInks[static_cast<size_t>(t.ink)]);
                const float  w = std::max(1.0f, static_cast<float>(t.width) * all * kStep);
                scratch_.clear();
                for (size_t i = 0; i < t.x.size(); ++i) scratch_.push_back(pen.at(static_cast<float>(t.x[i]) * all, kMiddle + static_cast<float>(t.y[i]) * all));
                if (scratch_.size() == 1) a_.disc(scratch_[0], 0.5f * w, c);
                else a_.polyline(scratch_, c, w, a_.roundStroke_);
            }
        } else if (showsFile(p)) {  // a landscape stands for a photo
            pen.disc(4.5f, y0 + 3.4f, 1.6f, paint(0xFFE066));
            pen.shape({{x0, y1 - 3.0f}, {-4.4f, y1 - 9.0f}, {0.2f, y1 - 4.0f}, {3.4f, y1 - 7.0f}, {x1, y1 - 2.0f}, {x1, y1}, {x0, y1}}, paint(0x2E8B57), paint(0x2E8B57), 0.4f);
        }
        if (tiny) return;
    } else {
        // As many dots as it has on the screen.
        D2D1_MATRIX_3X2_F was;
        a_.dc_->GetTransform(&was);
        const float zoom = std::hypot(was._11, was._12) * a_.dpi_ / 96.0f * kStep;
        const int   w = std::clamp(static_cast<int>(std::lround(2.0f * kWide * zoom)), 40, 960), h = std::max(1, static_cast<int>(std::lround(static_cast<float>(w) * high / kWide)));
        Shown&      q = screens_[p.id];
        q.frame       = screenFrame_;
        if (!q.bitmap || q.cell != w || q.picture != static_cast<int>(cam->changes() & 0x7fffffff)) {
            ckt::Picture is(w, h, 3);
            cam->look(is);
            if (keepPicture(q, is)) q.cell = w, q.picture = static_cast<int>(cam->changes() & 0x7fffffff);
        }
        const Point middle = pen.at(0.0f, 0.0f);
        a_.dc_->SetTransform(D2D1::Matrix3x2F::Rotation(90.0f * static_cast<float>(p.turn & 3)) * D2D1::Matrix3x2F::Translation(middle.x, middle.y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
        a_.image(q.bitmap, {x0 * kStep, y0 * kStep, x1 * kStep, y1 * kStep}, q.version, alpha);
        a_.dc_->SetTransform(was);
        // Which part of it the program has got: the corners of that, and what is outside of it a little darker.
        const ckt::Camera::Use& use = cam->use;
        if (use.at >= 0.0 && live_.time() - use.at < 1.5 && use.wide > 0) {
            const float  a = x0 + 2.0f * kWide * static_cast<float>(use.x) / static_cast<float>(s.w), b = a + 2.0f * kWide * static_cast<float>(use.wide) / static_cast<float>(s.w);
            const float  c = y0 + 2.0f * high * static_cast<float>(use.y) / static_cast<float>(s.h), d = c + 2.0f * high * static_cast<float>(use.high) / static_cast<float>(s.h);
            const Colour out = paint(0x000000, 0.22f), mark = paint(0xFFC14D);
            // (The picture is turned with the part, but never mirrored.)
            const float side = p.flip ? -1.0f : 1.0f;
            const auto  dim  = [&](float l, float t, float r, float b2) { a_.fillRect(pen.boxAt(side * l, t, side * r, b2), out); };
            if (c > y0 + 0.02f) dim(x0, y0, x1, c);
            if (d < y1 - 0.02f) dim(x0, d, x1, y1);
            if (a > x0 + 0.02f) dim(x0, c, a, d);
            if (b < x1 - 0.02f) dim(b, c, x1, d);
            for (float x : {a, b})
                for (float y : {c, d}) {
                    const float u = x == a ? 1.0f : -1.0f, v = y == c ? 1.0f : -1.0f, in = 0.08f;
                    pen.way({{side * (x + u * in), y + v * 1.1f}, {side * (x + u * in), y + v * in}, {side * (x + u * 1.1f), y + v * in}}, mark, 2.0f);
                }
        }
        if (showsFile(p) && !p.files.find(ckt::kPictureFile)) {
            pen.label(L"There is no picture yet: drop one here,", 0.0f, kMiddle - 0.6f, 0, kFontSmall, white);
            pen.label(L"or press \u201CLoad a picture\u201D below", 0.0f, kMiddle + 0.8f, 0, kFontSmall, white);
        }
        if (std::lround(p.get("scene")) == 2 && std::none_of(live_.sheet().parts.begin(), live_.sheet().parts.end(), [](const ckt::Part& o) { return o.is == ckt::Is::Pendulum; }))
            pen.label(L"There is no double pendulum in this circuit", 0.0f, kMiddle, 0, kFontSmall, paint(0x39434E));
    }
    // What it is, and what a program takes from it.
    pen.label(fromUtf8(s.name), -8.2f, -8.75f, 1, kFontKey, white);
    std::wstring says;
    if (!cam) says = L"";
    else if (!cam->joined) says = L"its ribbon leads nowhere";
    else if (cam->use.at >= 0.0 && live_.time() - cam->use.at < 1.5) says = wfmt(L"%d \u00D7 %d", cam->use.w, cam->use.h);
    else says = L"no program looks";
    pen.label(says, 9.9f, -8.75f, -1, kFontPin, cam && cam->joined && cam->use.at >= 0.0 && live_.time() - cam->use.at < 1.5 ? paint(0xFFC14D) : soft);
}

// ---- Drawing on the sheet that stands before it ------------------------------------------------------------------------------
// Where the mouse is on that, in thousandths of its height from its middle.
bool Lab::paperAt(float x, float y, const ckt::Part& p, float& u, float& v) const {
    const Point q = toSheet(x, y);
    float       a = q.x - static_cast<float>(p.at.x), b = q.y - static_cast<float>(p.at.y);
    for (int i = 0; i < (p.turn & 3); ++i) a = std::exchange(b, -a);
    const float high = highOf(p);
    u = a / (2.0f * high) * 1000.0f, v = (b - kMiddle) / (2.0f * high) * 1000.0f;
    return std::fabs(a) <= kWide && std::fabs(b - kMiddle) <= high;
}
bool Lab::paperUnder(float x, float y) const {
    const int i = under_.what == Under::Part ? sheet_.part(under_.id) : -1;
    float     u, v;
    return i >= 0 && drawsOn(sheet_.parts[static_cast<size_t>(i)]) && paperAt(x, y, sheet_.parts[static_cast<size_t>(i)], u, v);
}
bool Lab::beginStroke(float x, float y, const ckt::Part& p) {
    float u, v;
    if (!drawsOn(p) || !paperAt(x, y, p, u, v)) return false;
    if (p.text.size() > 400000) return a_.showNotice(L"The sheet is full: clear it first", true), true;
    const bool wipes = p.get("pen") > 3.5;
    group_.clear();
    before(wipes ? L"the rubber" : L"the drawing");
    drawn_.part   = p.id;
    drawn_.was    = p.text;
    if (!drawn_.was.empty() && drawn_.was.back() != '\n') drawn_.was += '\n';
    drawn_.stroke       = ckt::Stroke{};
    drawn_.stroke.ink   = std::clamp(static_cast<int>(p.get("pen")), 0, 4);
    drawn_.stroke.width = std::clamp(static_cast<int>(std::lround(10.0 * p.get("width"))), 1, 1000);
    hold_ = Hold::Draw;
    goOnStroke(x, y);
    return true;
}
void Lab::goOnStroke(float x, float y) {
    const int i = sheet_.part(drawn_.part);
    if (i < 0) return;
    ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    float      u, v;
    paperAt(x, y, p, u, v);  // (beyond the edge, too: the line leaves the sheet and may come back)
    ckt::Stroke& s  = drawn_.stroke;
    const int    nx = static_cast<int>(std::lround(std::clamp(u, -4000.0f, 4000.0f))), ny = static_cast<int>(std::lround(std::clamp(v, -4000.0f, 4000.0f)));
    if (!s.x.empty() && std::hypot(static_cast<double>(nx - s.x.back()), static_cast<double>(ny - s.y.back())) < 4.0) return;
    // A straight line needs no places between its ends.
    if (const size_t n = s.x.size(); n >= 2) {
        const double ax = s.x[n - 1] - s.x[n - 2], ay = s.y[n - 1] - s.y[n - 2], bx = nx - s.x[n - 1], by = ny - s.y[n - 1];
        if (ax * bx + ay * by > 0.0 && std::fabs(ax * by - ay * bx) < 0.8 * std::hypot(ax + bx, ay + by) && std::hypot(ax, ay) < 60.0) s.x.pop_back(), s.y.pop_back();
    }
    s.x.push_back(nx), s.y.push_back(ny);
    p.text = drawn_.was + ckt::lineOf(s);
    values();
}
void Lab::clearPaper(int id) {
    const int i = sheet_.part(id);
    if (i < 0 || sheet_.parts[static_cast<size_t>(i)].text.empty()) return;
    before(L"clearing the sheet");
    sheet_.parts[static_cast<size_t>(i)].text.clear();
    values();
}

// Values that change nothing at the moment are not shown: a pen where nobody draws.
bool Lab::matters(const ckt::Part& p, const ckt::Field& f) { return p.is != ckt::Is::Camera || drawsOn(p) || (std::strcmp(f.key, "pen") != 0 && std::strcmp(f.key, "width") != 0); }
void Lab::drawCameraButtons(const ckt::Part& p, float& y) {
    const int id = p.id;
    if (drawsOn(p)) button(boxOf(sideX_, y, 128.0f, 27.0f), {wPaper, id, 20}, L"Clear the sheet", false, [this, id] { clearPaper(id); }, L"Ctrl+Z brings the drawing back.");
    else if (showsFile(p)) button(boxOf(sideX_, y, 128.0f, 27.0f), {wPaper, id, 21}, L"Load a picture", false, [this, id] { loadPicture(id); }, L"A photo or a drawing from a file. You can also drop it on the window.");
    else return;
    y += 38.0f;
}

// ---- Pictures from files ------------------------------------------------------------------------------------------------------------
bool Lab::isPicture(const std::wstring& path) {
    for (const wchar_t* end : {L".jpg", L".jpeg", L".png", L".bmp", L".gif", L".tif", L".tiff", L".webp", L".heic", L".avif", L".ppm", L".pgm"})
        if (endsWith(path, end)) return true;
    return false;
}
// The camera that a picture is for: the one that is picked, or the only one there is.
int Lab::cameraFor() const {
    if (const ckt::Part* p = onlyPart()) return p->is == ckt::Is::Camera ? p->id : 0;
    int one = 0, many = 0;
    for (const ckt::Part& p : sheet_.parts)
        if (p.is == ckt::Is::Camera) one = p.id, ++many;
    return many == 1 ? one : 0;
}
void Lab::loadPicture(int id) {
    endEdit(true);
    wchar_t       file[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = a_.hwnd_;
    ofn.lpstrFilter = L"Pictures\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.heic;*.avif;*.ppm;*.pgm\0All files\0*.*\0";
    ofn.lpstrFile   = file;
    ofn.nMaxFile    = MAX_PATH;
    ofn.lpstrTitle  = L"The picture that the camera sees";
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok   = GetOpenFileNameW(&ofn) != FALSE;
    a_.lastFrame_   = 0.0;  // (the dialog held the program)
    if (ok) loadPicture(id, file);
}
bool Lab::loadPicture(int id, const std::wstring& path) {
    const int i = sheet_.part(id);
    if (i < 0) return false;
    ckt::Picture is;
    std::string  bytes, why;
    if (!loadPhoto(path, is)) {  // (Windows does not know .ppm and .pgm; the lab does)
        if (!readFile(path, bytes) || !ckt::readPicture(bytes, is, why)) return a_.showNotice(fileNameOf(path) + L" could not be read as a picture", true), false;
        if (const int by = (std::max(is.w, is.h) + kLoaded - 1) / kLoaded; by > 1) is = ckt::reduced(is, by);
        is = ckt::withEach(is, 3);
    }
    // Small drawings stay as they are; photos become a JPEG, which is much smaller.
    bytes = is.w * is.h <= 640 * 480 ? ckt::pngOf(is) : std::string();
    if (bytes.empty() || bytes.size() > 400000) bytes = ckt::jpegOf(is, 90, true);
    before(L"the picture");
    ckt::Part&       p = sheet_.parts[static_cast<size_t>(i)];
    const ckt::Kind& k = p.kind();
    for (size_t f = 0; f < k.fields.size(); ++f)
        if (std::strcmp(k.fields[f].key, "scene") == 0) p.v[f] = 1.0;
    p.files.put(ckt::kPictureFile, std::move(bytes));
    picked_ = {id};
    values();
    a_.showNotice(fileNameOf(path) + L" stands before " + fromUtf8(p.name) + wfmt(L" now, %d \u00D7 %d", is.w, is.h));
    return true;
}

// ---- What lies over the sheet: the pens below the paper, and what the mouse would draw ------------------------------------------------
void Lab::drawCameraTools() {
    const float step = kStep * zoom_;
    if (step < 5.0f) return;  // (too small to be hit)
    for (const ckt::Part& p : sheet_.parts) {
        if (p.is != ckt::Is::Camera || std::lround(p.get("scene")) > 1) continue;
        const int  id    = p.id;
        const auto place = [&](float x, float y, float w, float h) {  // of something in the part's own places, in the window
            for (int i = 0; i < (p.turn & 3); ++i) x = -std::exchange(y, x), std::swap(w, h);
            const Point c = toWindow(static_cast<float>(p.at.x) + x, static_cast<float>(p.at.y) + y);
            return Box{c.x - 0.5f * w * step, c.y - 0.5f * h * step, c.x + 0.5f * w * step, c.y + 0.5f * h * step};
        };
        if (const Box all = place(0.0f, 0.0f, 22.0f, 22.0f); all.right < area_.left || all.left > area_.right || all.bottom < area_.top || all.top > area_.bottom) continue;
        const auto word = [&](float x, float w, int tool, const std::wstring& label, std::function<void()> act, const wchar_t* tip) {
            const Box r  = place(x, 8.2f, w, 1.25f);
            const Id  me = {wPaper, id, tool};
            Hot&      h  = hot(r, me, std::move(act));
            h.title = label, h.tip = tip;
            round(r, 0.35f * step, hex(0xFFFFFF, over(me) ? 0.30f : 0.16f));
            if (step > 11.0f && !(p.turn & 1)) write(label, r, kFontSmallCenter, hex(0xFFFFFF, 0.95f));
            else if (step > 8.0f && !(p.turn & 1)) words(label, 0.5f * (r.left + r.right), 0.5f * (r.top + r.bottom), kFontPin, hex(0xFFFFFF, 0.95f), 0);
        };
        if (showsFile(p)) {
            word(0.0f, 9.0f, 10, L"Load a picture", [this, id] { loadPicture(id); }, L"A photo or a drawing from a file stands before the camera then. You can also drop it there.");
            continue;
        }
        static const wchar_t* const kNames[5] = {L"Black", L"Red", L"Green", L"Blue", L"Rubber"};
        const int now = std::clamp(static_cast<int>(p.get("pen")), 0, 4);
        for (int k = 0; k < 5; ++k) {
            const float  x  = -9.1f + 1.5f * static_cast<float>(k);
            const Box    r  = place(x, 8.2f, 1.4f, 1.4f);
            const Id     me = {wPaper, id, k};
            const Point  c{0.5f * (r.left + r.right), 0.5f * (r.top + r.bottom)};
            Hot&         h = hot(r, me, [this, id, k] {
                const int i = sheet_.part(id);
                if (i < 0) return;
                const ckt::Kind& kind = sheet_.parts[static_cast<size_t>(i)].kind();
                for (size_t f = 0; f < kind.fields.size(); ++f)
                    if (std::strcmp(kind.fields[f].key, "pen") == 0) setField(id, static_cast<int>(f), k);
            });
            h.title = kNames[k], h.tip = k < 4 ? L"Draw on the sheet with this pen. How wide it is stands in the panel at the right." : L"Wipes out what is drawn.";
            if (k < 4) {
                a_.disc(c, 0.46f * step, hex(ckt::kInks[static_cast<size_t>(k)])), a_.circle(c, 0.46f * step, hex(0xFFFFFF, 0.55f), 0.8f);
            } else {
                round({c.x - 0.5f * step, c.y - 0.3f * step, c.x + 0.5f * step, c.y + 0.3f * step}, 0.12f * step, hex(0xF2A7B5)), a_.fillRect({c.x + 0.08f * step, c.y - 0.3f * step, c.x + 0.38f * step, c.y + 0.3f * step}, hex(0xF6F7F8));
            }
            if (k == now) a_.circle(c, 0.66f * step, hex(0xFFC14D), std::max(1.2f, 0.13f * step));
            else if (over(me)) a_.circle(c, 0.66f * step, hex(0xFFFFFF, 0.6f), 1.0f);
        }
        word(8.1f, 3.6f, 11, L"Clear", [this, id] { clearPaper(id); }, L"An empty sheet. Ctrl+Z brings the drawing back.");
    }
    // The tip of the pen.
    if ((!held() && paperUnder(a_.mouseX_, a_.mouseY_) && !hotAt(a_.mouseX_, a_.mouseY_) && a_.mouseInside_) || hold_ == Hold::Draw) {
        const int i = sheet_.part(hold_ == Hold::Draw ? drawn_.part : under_.id);
        if (i < 0) return;
        const ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
        const float      r = static_cast<float>(0.01 * p.get("width")) * highOf(p) * step;
        const int        k = std::clamp(static_cast<int>(p.get("pen")), 0, 4);
        const Point      c{a_.mouseX_, a_.mouseY_};
        if (hold_ != Hold::Draw && k < 4) a_.disc(c, r, hex(ckt::kInks[static_cast<size_t>(k)], 0.45f));
        a_.circle(c, std::max(2.0f, r), hex(k < 4 ? 0xFFFFFF : 0x6B747F, 0.9f), 1.0f);
    }
}

// ---- The windows of programs ------------------------------------------------------------------------------------------------------------
// Where a new one hides as little as possible of the circuit and of the others.
void Lab::place(Opened& n) const {
    std::vector<Box> parts;
    for (const ckt::Part& p : sheet_.parts) {  // (to hide half of a small one is worse than a corner of a large one)
        const ckt::Rect b = sheet_.box(p);
        const Point     c = toWindow(static_cast<float>(b.x0), static_cast<float>(b.y0)), d = toWindow(static_cast<float>(b.x1), static_cast<float>(b.y1));
        parts.push_back({c.x - 6.0f, c.y - 6.0f, d.x + 6.0f, d.y + 6.0f});
    }
    const float left = area_.left + 10.0f, top = area_.top + 10.0f, right = std::max(left, area_.right - n.wide - 12.0f), bottom = std::max(top, area_.bottom - n.high - 40.0f);
    float       least = 1e30f;
    for (int i = 0; i <= 24; ++i)
        for (int j = 0; j <= 12; ++j) {
            const float x = right + (left - right) * static_cast<float>(i) / 24.0f, y = top + (bottom - top) * static_cast<float>(j) / 12.0f;
            const auto  over = [&](const Box& b) { return std::max(0.0f, std::min(x + n.wide, b.right) - std::max(x, b.left)) * std::max(0.0f, std::min(y + n.high, b.bottom) - std::max(y, b.top)); };
            float       cost = 0.02f * n.wide * (static_cast<float>(i) + 0.5f * static_cast<float>(j));  // (else at the right, and at the top)
            for (const Box& b : parts) cost += over(b) * (1.0f + 3.0f * over(b) / ((b.right - b.left) * (b.bottom - b.top)));
            for (const Opened& o : opened_)
                if (&o != &n && o.right > 0.0f) cost += 4.0f * over({o.x - 8.0f, o.y - 8.0f, o.x + o.wide + 8.0f, o.y + o.high + 8.0f});
            if (cost < least) least = cost, n.x = x, n.y = y;
        }
}
namespace {
constexpr float kSlide = 24.0f;  // how high the row of a slider is
float rowsOf(const ckt::Shown& s) { return s.sliders.empty() ? 0.0f : 8.0f + kSlide * static_cast<float>(s.sliders.size()); }
float highOf(const ckt::Shown& s, float wide) { return s.is ? wide * static_cast<float>(s.h) / static_cast<float>(std::max(1, s.w)) : 0.0f; }
}  // namespace

// They lie over the sheet: one can move them by their title, make them larger at their corner, and close them. Keys go to the program
// whose window was clicked last.
void Lab::drawOpened() {
    ++openedFrame_;
    size_t many = 0;
    for (size_t i = 0; i < live_.sheet().parts.size(); ++i) {
        if (!ckt::isBoard(live_.sheet().parts[i].is)) continue;
        const int            id = live_.sheet().parts[i].id;
        const ckt::Computer* c  = live_.computer(static_cast<int>(i));
        const ckt::Windows*  w  = c && c->on() && !c->program().over() ? c->program().windows() : nullptr;
        if (!w) continue;
        for (const ckt::Shown& s : w->all()) {
            if (!s.is && s.sliders.empty()) continue;  // (there is nothing in it yet)
            auto       q     = std::find_if(opened_.begin(), opened_.end(), [&](const Opened& o) { return o.part == id && o.title == s.title; });
            const bool fresh = q == opened_.end();
            if (fresh) opened_.emplace_back(), q = std::prev(opened_.end()), q->part = id, q->title = s.title;
            if (fresh || (s.is && !q->sized && !q->moved)) {  // as wide as its picture, if there is room
                q->sized = s.is != nullptr;
                q->wide  = std::clamp(static_cast<float>(s.is ? s.w : 300), s.sliders.empty() ? 150.0f : 260.0f, std::clamp(0.34f * (area_.right - area_.left), 260.0f, 420.0f));
                q->high  = kTitle + rowsOf(s) + highOf(s, q->wide);
                q->right = 0.0f;
            }
            q->frame = openedFrame_, q->shown = &s, ++many;
        }
    }
    for (size_t k = opened_.size(); k-- > 0;)  // those that are closed
        if (opened_[k].frame != openedFrame_) safeRelease(opened_[k].is.bitmap), opened_.erase(opened_.begin() + static_cast<std::ptrdiff_t>(k));
    if (!many) openedFocus_ = 0;
    for (Opened& q : opened_) {
        const ckt::Shown& s = *q.shown;
        q.high = kTitle + rowsOf(s) + highOf(s, q.wide);
        // One that nobody has moved gets a place, and another one if a panel has taken that.
        const bool hidden = q.x + q.wide > area_.right || q.y + q.high > area_.bottom;
        if (q.right <= 0.0f || (hidden && !q.moved && (q.right != area_.right || q.bottom != area_.bottom))) place(q), q.right = area_.right, q.bottom = area_.bottom;
        q.x    = std::clamp(q.x, area_.left + 60.0f - q.wide, std::max(area_.left, area_.right - 40.0f));  // (its title stays in sight)
        q.y    = std::clamp(q.y, area_.top, std::max(area_.top, area_.bottom - kTitle));
        if (!q.key) q.key = ++openedCount_;
        if (s.is && s.is->w > 0 && (!q.is.bitmap || q.is.picture != static_cast<int>(s.changes & 0x7fffffff)) && keepPicture(q.is, *s.is)) q.is.picture = static_cast<int>(s.changes & 0x7fffffff);
        const int  key = q.key;
        const Box  all = {q.x, q.y, q.x + q.wide, q.y + q.high}, title = {q.x, q.y, q.x + q.wide, q.y + kTitle}, body = {q.x, title.bottom + rowsOf(s), q.x + q.wide, q.y + q.high};
        q.picture      = body;
        const bool front = openedFocus_ == key;
        const auto find  = [this, key] { return std::find_if(opened_.begin(), opened_.end(), [key](const Opened& o) { return o.key == key; }); };
        const auto toTop = [this, find, key] {
            const auto it = find();
            if (it == opened_.end()) return;
            openedFocus_ = key, codeFocus_ = false;
            std::rotate(it, std::next(it), opened_.end());
        };
        round({all.left + 1.0f, all.top + 3.0f, all.right + 2.0f, all.bottom + 4.0f}, 4.0f, hex(0x000000, theme::kShadowAlpha));
        round(all, 3.0f, hex(theme::kSurface));
        if (s.is && q.is.bitmap) a_.image(q.is.bitmap, body, q.is.version, 1.0f);
        {
            Hot& b = hot({all.left, title.bottom, all.right, body.top}, {wOpened, key, 4}, nullptr);
            b.drag = [toTop](float, float, bool first) { if (first) toTop(); }, b.cursor = IDC_ARROW;
        }
        // Its sliders.
        float label = 0.0f, number = 0.0f, y = title.bottom + 4.0f;
        for (const ckt::Slider& k : s.sliders)
            label = std::max(label, widthOf(fromUtf8(k.name), kFontSmall)), number = std::max({number, widthOf(std::to_wstring(k.most), kFontSmall), widthOf(std::to_wstring(k.least), kFontSmall)});
        label = std::min(label, 0.42f * q.wide);
        for (size_t i = 0; i < s.sliders.size(); ++i, y += kSlide) {
            const ckt::Slider& k     = s.sliders[i];
            const float        x0    = q.x + 12.0f + label + 14.0f, x1 = std::max(x0 + 20.0f, q.x + q.wide - 26.0f - number), cy = y + 0.5f * kSlide;
            const Id           id{wOpened, key, 100 + static_cast<int>(i)};
            const auto         slide = [this, find, name = k.name](double at) {
                const auto it = find();
                if (ckt::Windows* const w = it == opened_.end() ? nullptr : windowsOf(it->part)) w->slides(it->title, name, static_cast<int>(std::lround(at)));
            };
            Hot& h  = hot({x0 - 9.0f, y, x1 + 9.0f, y + kSlide}, id, nullptr);
            h.title = fromUtf8(k.name), h.tip = wfmt(L"A slider of the program, from %d to %d. It asks with cv2.getTrackbarPos() where it is.", k.least, k.most);
            h.drag  = [slide, toTop, x0, x1, least = k.least, most = k.most](float mx, float, bool first) {
                if (first) toTop();
                slide(least + static_cast<double>(std::clamp((mx - x0) / (x1 - x0), 0.0f, 1.0f)) * (most - least));
            };
            h.wheel = [slide, at = k.at](double notches, bool) { slide(at + notches); }, h.steps = true;
            const bool  held = down(id), o = held || over(id);
            const float kx   = x0 + (x1 - x0) * static_cast<float>(static_cast<double>(k.at - k.least) / std::max(1, k.most - k.least)), kr = held ? 6.5f : o ? 6.0f : 5.0f;
            write(cut(fromUtf8(k.name), label + 2.0f, kFontSmall), {q.x + 12.0f, y, x0, y + kSlide}, kFontSmall, hex(o ? theme::kText : theme::kMuted));
            round({x0, cy - 2.0f, x1, cy + 2.0f}, 2.0f, hex(theme::kTrack));
            if (kx > x0 + 0.5f) round({x0, cy - 2.0f, kx, cy + 2.0f}, 2.0f, hex(theme::kAccent, o ? 1.0f : 0.8f));
            a_.disc({kx, cy}, kr, hex(theme::kKnob));
            a_.circle({kx, cy}, kr, hex(theme::kAccent), 2.0f);
            write(std::to_wstring(k.at), {x1, y, all.right - 12.0f, y + kSlide}, kFontSmallRight, hex(theme::kText));
        }
        edge(all, 3.0f, hex(front ? theme::kAccent : theme::kLine), front ? 1.6f : 1.0f);
        if (s.is) {
            const auto button = [this] { return holdButton_ == 1 ? 0 : holdButton_ == 3 ? 1 : 2; };  // (OpenCV's order)
            Hot&       b      = hot(body, {wOpened, key, 0}, nullptr);
            b.cursor = IDC_ARROW;
            b.drag   = [this, toTop, button, key](float mx, float my, bool first) {
                if (first) toTop();
                touch(key, first ? (pressTwice_ ? 7 : 1) + button() : 0, mx, my);
            };
            b.drop = [this, button, key](float mx, float my) { touch(key, 4 + button(), mx, my); };
            if (s.listens) b.wheel = [this, key](double notches, bool) { touch(key, 10, a_.mouseX_, a_.mouseY_, static_cast<int>(notches)); }, b.steps = true;
            else b.title = fromUtf8(q.title), b.tip = L"A window that the program has opened. After a click into it, the keys that you press go to the program: cv2.waitKey() gets them.";
        }
        Hot& t = hot(title, {wOpened, key, 1}, nullptr);
        t.drag = [this, find, toTop](float mx, float my, bool first) {
            if (first) toTop();
            const auto it = find();
            if (it == opened_.end()) return;
            if (first) openedAt_ = {mx - it->x, my - it->y};
            it->x = mx - openedAt_.x, it->y = my - openedAt_.y, it->moved = true;
        };
        t.cursor = IDC_ARROW;
        const std::wstring size = s.is ? wfmt(L"%d \u00D7 %d", s.w, s.h) : L"";
        const float        room = q.wide - 40.0f, takes = widthOf(size, kFontSmall) + 12.0f;
        write(cut(fromUtf8(s.says.empty() ? s.title : s.says), std::max(40.0f, room - (room > 150.0f ? takes : 0.0f)), kFontKey), {title.left + 10.0f, title.top, title.right, title.bottom}, kFontKey, hex(front ? theme::kText : theme::kMuted));
        if (room > 150.0f) write(size, {title.left, title.top, title.right - 32.0f, title.bottom}, kFontSmallRight, hex(theme::kFaint));
        const Id shut{wOpened, key, 2};
        hot({title.right - 28.0f, title.top, title.right, title.bottom}, shut, [this, find] {
            const auto it = find();
            if (ckt::Windows* const w = it == opened_.end() ? nullptr : windowsOf(it->part)) w->hide(it->title);
        }).tip = L"Closes the window. The program opens it again when it shows the next picture there.";
        drawIcon(Icon::Close, title.right - 15.0f, 0.5f * (title.top + title.bottom), hex(over(shut) ? theme::kText : theme::kFaint));
        const Id  corner{wOpened, key, 3};
        const Box grip = {all.right - 16.0f, all.bottom - 16.0f, all.right, all.bottom};
        Hot&      g    = hot(grip, corner, nullptr);
        g.cursor = IDC_SIZENWSE, g.title = L"Size", g.tip = L"Drag it to make the window larger or smaller.";
        g.drag = [this, find](float mx, float, bool first) {
            const auto it = find();
            if (it == opened_.end()) return;
            if (first) openedAt_ = {mx - it->wide, 0.0f};
            it->wide = std::clamp(mx - openedAt_.x, 110.0f, std::max(200.0f, area_.right - area_.left)), it->moved = true;
        };
        for (float d : {4.0f, 8.0f, 12.0f}) stroke(all.right - d - 1.0f, all.bottom - 3.0f, all.right - 3.0f, all.bottom - d - 1.0f, hex(over(corner) ? 0xFFFFFF : 0xB8C0C8, 0.85f), 1.2f);
    }
}
ckt::Windows* Lab::openedWindows() const {
    const auto it = std::find_if(opened_.begin(), opened_.end(), [this](const Opened& o) { return o.key == openedFocus_; });
    return openedFocus_ && it != opened_.end() ? windowsOf(it->part) : nullptr;
}
ckt::Windows* Lab::windowsOf(int part) const {
    const int            i = live_.sheet().part(part);
    const ckt::Computer* c = i < 0 ? nullptr : live_.computer(i);
    return c ? c->program().windows() : nullptr;
}
// What the mouse does over a picture, for a program that wants to know it (cv2.setMouseCallback): in OpenCV's numbers, and in the picture's dots.
void Lab::touch(int key, int what, float x, float y, int notches) {
    const auto              it = std::find_if(opened_.begin(), opened_.end(), [key](const Opened& o) { return o.key == key; });
    ckt::Windows* const     w  = it == opened_.end() ? nullptr : windowsOf(it->part);
    const ckt::Shown* const s  = w ? w->find(it->title) : nullptr;
    if (!s || !s->listens || s->w < 1 || s->h < 1) return;
    const Box& b     = it->picture;
    const auto place = [](float at, float from, float to, int n) { return std::clamp(static_cast<int>(std::floor((at - from) / std::max(1.0f, to - from) * static_cast<float>(n))), 0, n - 1); };
    int        flags = hold_ != Hold::Widget ? 0 : holdButton_ == 1 ? 1 : holdButton_ == 3 ? 2 : 4;
    flags |= (GetKeyState(VK_CONTROL) < 0 ? 8 : 0) | (GetKeyState(VK_SHIFT) < 0 ? 16 : 0) | (GetKeyState(VK_MENU) < 0 ? 32 : 0);
    w->touches({it->title, "", what, place(x, b.left, b.right, s->w), place(y, b.top, b.bottom, s->h), flags + notches * 120 * 65536});
}
// The numbers that OpenCV gives for keys that are no letters, on a Raspberry Pi as on any Linux.
bool Lab::openedKey(WPARAM k) {
    ckt::Windows* w = openedWindows();
    if (!w) return openedFocus_ = 0, false;
    static const std::pair<WPARAM, int> kKeys[] = {{VK_LEFT, 0xFF51},  {VK_UP, 0xFF52},    {VK_RIGHT, 0xFF53},  {VK_DOWN, 0xFF54}, {VK_PRIOR, 0xFF55}, {VK_NEXT, 0xFF56}, {VK_HOME, 0xFF50}, {VK_END, 0xFF57},
                                                   {VK_INSERT, 0xFF63}, {VK_DELETE, 0xFFFF}, {VK_ESCAPE, 27}};
    for (const auto& [key, number] : kKeys)
        if (key == k) return w->press(number), true;
    return k < VK_F1 || k > VK_F24;  // (the others come as letters: typed())
}

}  // namespace dpapp
