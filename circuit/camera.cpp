// =============================================================================
//  circuit/camera.cpp  -  cameras, and what stands before them (see camera.hpp)
// =============================================================================
//  Where the numbers come from: the modes are those that libcamera lists for the
//  camera modules ("rpicam-hello --list-cameras"); how a camera finds its exposure
//  follows libcamera's AGC for the Raspberry Pi: the picture is to be 0.16 of the
//  range on the whole, but its brightest parts at least a half, so a white sheet
//  comes out light grey. How much light reaches a dot follows from the f-number of
//  the lens and from the size of the dot; how much noise there is, from the
//  electrons that this makes.
// =============================================================================
#include "camera.hpp"
#include "parts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace ckt {

const std::vector<Retina>& sensors() {
    static const std::vector<Retina> kAll = {
        {"ov5647", "Camera Module 1", 2592, 1944, 1400, 0.045, 4300.0, 4.0, 1.0, 63.9, 0.20, 0.0, 1.35, 1.60, true,
         {{640, 480, 16, 0, 2560, 1920, 58.92}, {1296, 972, 0, 0, 2592, 1944, 46.34}, {1920, 1080, 348, 434, 1928, 1080, 32.81}, {2592, 1944, 0, 0, 2592, 1944, 15.63}}},
        {"imx219", "Camera Module 2", 3280, 2464, 1120, 0.041, 4300.0, 2.5, 1.0, 10.67, 0.20, 0.0, 1.75, 1.65, true,
         {{640, 480, 1000, 752, 1280, 960, 103.33}, {1640, 1232, 0, 0, 3280, 2464, 41.85}, {1920, 1080, 680, 692, 1920, 1080, 47.57}, {3280, 2464, 0, 0, 3280, 2464, 21.19}}},
        {"imx708", "Camera Module 3", 4608, 2592, 1400, 0.085, 4000.0, 2.0, 1.12, 16.0, 0.25, 8.9, 2.05, 1.75, true,
         {{1536, 864, 768, 432, 3072, 1728, 120.13}, {2304, 1296, 0, 0, 4608, 2592, 56.03}, {4608, 2592, 0, 0, 4608, 2592, 14.35}}},
        {"ov2640", "OV2640", 1600, 1200, 2200, 0.020, 12000.0, 25.0, 1.0, 32.0, 0.05, 0.0, 1.50, 1.60, false,
         {{400, 296, 0, 0, 1600, 1200, 50.0}, {800, 600, 0, 0, 1600, 1200, 25.0}, {1600, 1200, 0, 0, 1600, 1200, 12.5}}}};
    return kAll;
}
const std::uint32_t kInks[5]     = {0x23262B, 0xD62828, 0x1E9E4A, 0x1F5FD0, 0xEEEEEC};
const char* const   kPictureFile = "picture";

namespace {

using U8 = unsigned char;

constexpr std::uint32_t kPaper = 0xEEEEEC, kWall = 0xD9DDE1, kStand = 0x39434E, kUpper = 0xE8761F, kLower = 0x12A3AE;  // (the arms as in the rest of the simulator)

// ---- Light, and the numbers in which pictures say how much there is of it (sRGB) ------------------------------------------------------
struct Tones {
    std::array<float, 256> light{};   // 0 to 1
    std::array<U8, 4097>   number{};  // of a light in 4096 steps
    Tones() {
        for (int k = 0; k < 256; ++k) {
            const double v = k / 255.0;
            light[static_cast<size_t>(k)] = static_cast<float>(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4));
        }
        for (int k = 0; k <= 4096; ++k) number[static_cast<size_t>(k)] = static_cast<U8>(std::lround(255.0 * of(k / 4096.0)));
    }
    static double of(double light) { return light <= 0.0031308 ? 12.92 * light : 1.055 * std::pow(light, 1.0 / 2.4) - 0.055; }
};
const Tones& tones() {
    static const Tones kTones;
    return kTones;
}
U8 numberOf(float light) { return tones().number[static_cast<size_t>(std::clamp(light, 0.0f, 1.0f) * 4096.0f + 0.5f)]; }

// Numbers at random, mostly near 0, 16 is their usual size: more of them than a row has dots, so that each row can begin anywhere.
const std::vector<signed char>& grain() {
    static const std::vector<signed char> kGrain = [] {
        std::vector<signed char> g(65536 + 3 * 8192);
        std::uint32_t            x = 88172645u;
        const auto               some = [&x] { return x ^= x << 13, x ^= x >> 17, x ^= x << 5, (x >> 8) / 16777216.0; };
        for (signed char& v : g) v = static_cast<signed char>(std::clamp(std::sqrt(-2.0 * std::log(some() + 1e-9)) * std::cos(2.0 * kPi * some()) * 16.0, -100.0, 100.0));
        return g;
    }();
    return kGrain;
}

// ---- What a picture shows: its dots, and the places before the camera that they belong to -----------------------------------------------
// (Lengths are parts of the height that the whole sensor sees, counted from its middle: u to the right, v down.)
struct Window {
    float u0 = 0.0f, v0 = 0.0f, du = 0.0f, dv = 0.0f;  // the middle of the first dot, and the way to the next one
    float dot() const { return 0.5f * (du + dv); }
};
Window windowOf(const Retina& s, int x, int y, int wide, int high, const Picture& p) {
    Window     w;
    const auto h = static_cast<float>(s.h);
    w.du = static_cast<float>(wide) / h / static_cast<float>(p.w), w.dv = static_cast<float>(high) / h / static_cast<float>(p.h);
    w.u0 = (static_cast<float>(x) - 0.5f * static_cast<float>(s.w)) / h + 0.5f * w.du, w.v0 = static_cast<float>(y) / h - 0.5f + 0.5f * w.dv;
    return w;
}
void fill(Picture& p, std::uint32_t rgb) {
    for (size_t k = 0; k + 2 < p.dots.size(); k += 3) p.dots[k] = static_cast<U8>(rgb >> 16), p.dots[k + 1] = static_cast<U8>(rgb >> 8 & 255), p.dots[k + 2] = static_cast<U8>(rgb & 255);
}

// A stroke, or an arm: a line with round ends. How much of a dot in the row at v it covers.
struct Bar {
    float ax, ay, bx, by, r;
    // Which dots of a row it may touch: from, up to (exclusive).
    std::pair<int, int> reach(float v, const Window& w, int wide) const {
        const float far = r + w.dot(), dx = bx - ax, dy = by - ay, length = std::hypot(dx, dy);
        if (v < std::min(ay, by) - far || v > std::max(ay, by) + far) return {0, 0};
        float lo = std::min(ax, bx) - far, hi = std::max(ax, bx) + far;
        if (std::fabs(dy) > 1e-3f * length && length > 1e-6f) {  // (the strip on both sides of the line)
            const float middle = ax + (v - ay) * dx / dy, side = far * length / std::fabs(dy);
            lo = std::max(lo, middle - side), hi = std::min(hi, middle + side);
        }
        const auto at = [&](float u) { return static_cast<int>(std::clamp((u - w.u0) / w.du, -1.0f, static_cast<float>(wide) + 1.0f)); };
        const int  from = std::max(0, at(lo)), to = std::min(wide, at(hi) + 2);
        return {from, std::max(from, to)};
    }
    float covers(float u, float v, float dot) const {
        const float dx = bx - ax, dy = by - ay, px = u - ax, py = v - ay, all = dx * dx + dy * dy;
        const float t = all > 0.0f ? std::clamp((px * dx + py * dy) / all, 0.0f, 1.0f) : 0.0f;
        return std::clamp((r - std::hypot(px - t * dx, py - t * dy)) / dot + 0.5f, 0.0f, 1.0f);
    }
};

// ---- The sheet -----------------------------------------------------------------------------------------------------------------------
void drawSheet(const std::vector<Stroke>& all, Picture& p, const Window& w) {
    fill(p, kPaper);
    std::vector<U8> wet(static_cast<size_t>(p.w) * static_cast<size_t>(p.h));  // where the stroke is: laid over itself it does not become darker
    for (const Stroke& s : all) {
        int top = p.h, bottom = 0, left = p.w, right = 0;
        for (size_t k = 0; k < s.x.size(); ++k) {
            const size_t m = k ? k - 1 : k;
            if (k == 0 && s.x.size() > 1) continue;
            const Bar b{0.001f * static_cast<float>(s.x[m]), 0.001f * static_cast<float>(s.y[m]), 0.001f * static_cast<float>(s.x[k]), 0.001f * static_cast<float>(s.y[k]), 0.0005f * static_cast<float>(s.width)};
            const float far = b.r + w.dot();
            const int   y0 = std::max(0, static_cast<int>(std::floor((std::min(b.ay, b.by) - far - w.v0) / w.dv))), y1 = std::min(p.h, static_cast<int>(std::ceil((std::max(b.ay, b.by) + far - w.v0) / w.dv)) + 1);
            for (int y = y0; y < y1; ++y) {
                const float v           = w.v0 + static_cast<float>(y) * w.dv;
                const auto [from, to]   = b.reach(v, w, p.w);
                U8* const row           = &wet[static_cast<size_t>(y) * static_cast<size_t>(p.w)];
                for (int x = from; x < to; ++x) row[x] = std::max(row[x], static_cast<U8>(255.0f * b.covers(w.u0 + static_cast<float>(x) * w.du, v, w.dot())));
                if (from < to) top = std::min(top, y), bottom = std::max(bottom, y + 1), left = std::min(left, from), right = std::max(right, to);
            }
        }
        const std::uint32_t ink = kInks[std::clamp(s.ink, 0, 4)];
        for (int y = top; y < bottom; ++y) {
            U8* const row = &wet[static_cast<size_t>(y) * static_cast<size_t>(p.w)];
            U8*       out = p.row(y) + 3 * left;
            for (int x = left; x < right; ++x, out += 3) {
                const int c = std::exchange(row[x], U8{0});
                if (c == 0) continue;
                for (int k = 0; k < 3; ++k) out[k] = static_cast<U8>(out[k] + (static_cast<int>(ink >> (16 - 8 * k) & 255) - out[k]) * c / 255);
            }
        }
    }
}

// ---- A picture ------------------------------------------------------------------------------------------------------------------------
// It fills all that the sensor sees; what is too long on one side is cut off there. Each dot is the light of all of the picture's that lie in it.
struct Mix {  // of a row or a column: so many of the picture's dots, from the first one, with these shares
    int                first = 0;
    std::vector<float> parts;
};
std::vector<Mix> mixes(double from, double step, int n, int of) {  // the middle of the first dot, the way to the next one, in the picture's dots
    std::vector<Mix> r(static_cast<size_t>(n));
    const double     half = 0.5 * std::max(1.0, step);
    for (int k = 0; k < n; ++k) {
        Mix&         m = r[static_cast<size_t>(k)];
        const double c = from + k * step, a = c - half, b = c + half;
        const int    first = std::clamp(static_cast<int>(std::floor(a)), 0, of - 1), last = std::clamp(static_cast<int>(std::ceil(b)) - 1, first, of - 1);
        m.first = first;
        double sum = 0.0;
        for (int i = first; i <= last; ++i) {
            const double share = std::max(1e-6, std::min(b, i + 1.0) - std::max(a, static_cast<double>(i)));
            m.parts.push_back(static_cast<float>(share)), sum += share;
        }
        for (float& x : m.parts) x = static_cast<float>(x / sum);
    }
    return r;
}
void drawPicture(const Picture& of, double aspect, Picture& p, const Window& w) {
    const double     size = std::min(of.w / aspect, static_cast<double>(of.h));  // its dots for the height of what the sensor sees
    const auto       across = mixes(0.5 * of.w + w.u0 * size, w.du * size, p.w, of.w), down = mixes(0.5 * of.h + w.v0 * size, w.dv * size, p.h, of.h);
    const size_t     each = static_cast<size_t>(of.each), n = 3 * static_cast<size_t>(p.w);
    const auto&      light = tones().light;
    std::vector<float> sum(n);
    std::vector<std::vector<float>> kept(4);  // the last rows of the picture, made as wide as this one
    std::vector<int>   whose;
    const auto row = [&](int y) -> const std::vector<float>& {
        for (size_t k = 0; k < whose.size(); ++k)
            if (whose[k] == y) return kept[k];
        const size_t slot = static_cast<size_t>(y) % kept.size();
        if (whose.size() < kept.size()) whose.assign(kept.size(), -1);
        std::vector<float>& to = kept[slot];
        whose[slot]            = y;
        to.assign(n, 0.0f);
        const U8* const in = of.row(y);
        for (size_t x = 0; x < static_cast<size_t>(p.w); ++x) {
            const Mix& m = across[x];
            for (size_t i = 0; i < m.parts.size(); ++i) {
                const U8* const q = in + (static_cast<size_t>(m.first) + i) * each;
                for (size_t c = 0; c < 3; ++c) to[3 * x + c] += m.parts[i] * light[q[of.each == 1 ? 0 : c]];
            }
        }
        return to;
    };
    for (int y = 0; y < p.h; ++y) {
        const Mix& m = down[static_cast<size_t>(y)];
        std::fill(sum.begin(), sum.end(), 0.0f);
        for (size_t i = 0; i < m.parts.size(); ++i) {
            const std::vector<float>& r = row(m.first + static_cast<int>(i));
            for (size_t k = 0; k < n; ++k) sum[k] += m.parts[i] * r[k];
        }
        U8* const out = p.row(y);
        for (size_t k = 0; k < n; ++k) out[k] = numberOf(sum[k]);
    }
}

// ---- A chart ----------------------------------------------------------------------------------------------------------------------------
// The 24 patches of a ColorChecker, whose colours are known, and below them a star and lines for how sharp a picture is.
std::uint32_t chartAt(double u, double v) {
    static const std::uint32_t kPatches[24] = {0x735244, 0xC29682, 0x627A9D, 0x576C43, 0x8580B1, 0x67BDAA, 0xD67E2C, 0x505BA6, 0xC15A63, 0x5E3C6C, 0x9DBC40, 0xE0A32E,
                                               0x383D96, 0x469449, 0xAF363C, 0xE7C71F, 0xBB5695, 0x0885A1, 0xF3F3F2, 0xC8C8C8, 0xA0A0A0, 0x7A7A79, 0x555555, 0x343434};
    constexpr std::uint32_t kBoard = 0x1E1E20, kWhite = 0xF3F3F2, kBlack = 0x242424;
    if (std::fabs(u) > 0.64 || std::fabs(v) > 0.48) return 0x8A8D91;
    const double x = (u + 0.6) / 0.2, y = (v + 0.44) / 0.15;
    if (x >= 0.0 && x < 6.0 && y >= 0.0 && y < 4.0) {
        const double a = x - std::floor(x) - 0.5, b = y - std::floor(y) - 0.5;
        return std::fabs(a) < 0.45 && std::fabs(b) < 0.43 ? kPatches[static_cast<int>(y) * 6 + static_cast<int>(x)] : kBoard;
    }
    if (v < 0.19 || v > 0.45 || std::fabs(u) > 0.6) return kBoard;
    const double s = u + 0.46, t = v - 0.32, r = std::hypot(s, t);
    if (r < 0.125) return static_cast<int>(std::floor(std::atan2(t, s) / kPi * 18.0 + 36.0)) % 2 ? kBlack : kWhite;  // a star of 18 rays
    if (u > -0.3 && u < 0.24) {  // lines that become finer and finer: eleven groups of them
        const int    group = static_cast<int>((u + 0.3) / 0.049);
        const double wide  = 0.012 * std::pow(0.8, group), at = std::fmod(u + 0.3, 0.049);
        if (at > 0.043) return kWhite;
        return std::fmod(at, 2.0 * wide) < wide ? kBlack : kWhite;
    }
    if (u > 0.28) return u - 0.44 + 0.09 * t > 0.0 ? kBlack : kWhite;  // an edge that leans a little
    return kWhite;
}
void drawChart(Picture& p, const Window& w) {
    const auto& light = tones().light;
    for (int y = 0; y < p.h; ++y) {
        U8* out = p.row(y);
        for (int x = 0; x < p.w; ++x, out += 3) {
            float      sum[3] = {};
            const auto look   = [&](int n) {
                for (int k = 0; k < n * n; ++k) {
                    const std::uint32_t c = chartAt(w.u0 + (x + (k % n + 0.5) / n - 0.5) * w.du, w.v0 + (y + (k / n + 0.5) / n - 0.5) * w.dv);
                    for (int i = 0; i < 3; ++i) sum[i] += light[c >> (16 - 8 * i) & 255] / static_cast<float>(n * n);
                }
            };
            look(4);
            for (int i = 0; i < 3; ++i) out[i] = numberOf(sum[i]);
        }
    }
}

// ---- The part -----------------------------------------------------------------------------------------------------------------------------
class Lens : public Device, public Camera {
public:
    enum Scene { Sheet, Photo, Swing, Chart };
    explicit Lens(const Part& p) { set(p); }

    void set(const Part& p) override {
        const auto  kind  = std::clamp(static_cast<int>(p.get("camera")), 0, static_cast<int>(sensors().size()) - 1);
        const auto  scene = static_cast<Scene>(std::clamp(static_cast<int>(p.get("scene")), 0, 3));
        const auto* file  = p.files.find(kPictureFile);
        const auto  text  = scene == Sheet ? p.text : std::string();
        const double shade = 0.01 * p.get("shade");
        lux_ = p.get("lux"), near_ = 1.0 / std::max(0.05, p.get("distance"));
        if (kind != kind_ || scene != scene_ || shade != shade_ || text != text_ || (scene == Photo && (file ? *file : std::string()) != file_)) {
            kind_ = kind, scene_ = scene, shade_ = shade, text_ = text;
            strokes_ = strokesOf(text_);
            if (scene == Photo) {
                file_ = file ? *file : std::string();
                std::string why;
                if (file_.empty() || !readPicture(file_, photo_, why)) photo_ = Picture();
                else photo_ = withEach(upright(photo_), 3);
            }
            changed();
        }
    }
    void     plan(Plan&) override {}
    void     load(Load&) override {}
    double   heat() const override { return 0.0; }
    bool     accept(const View& v, const double*) override {
        if (scene_ == Swing && swings_ && (way_.empty() || v.t1 - way_.back().t > 8e-4 || v.t1 < way_.back().t)) {
            if (!way_.empty() && v.t1 < way_.back().t) way_.clear();
            way_.push_back(pose(v.t1));
            while (way_.size() > 4 && way_.front().t < v.t1 - 2.0) way_.pop_front();
            ++changes_;
        }
        for (size_t k = 0; k < orders_.size();) {
            const std::shared_ptr<Print> p = orders_[k].lock();
            const bool                   due = p && v.t1 >= p->how.starts + p->how.exposure + p->how.read;
            if (due && p->is.w == 0) p->is = Picture(p->w, p->h, 3), take(p->how, p->is);
            if (!p || due) orders_.erase(orders_.begin() + static_cast<std::ptrdiff_t>(k));
            else ++k;
        }
        return false;
    }
    void order(const std::shared_ptr<Print>& p) override {
        if (orders_.size() < 32) orders_.push_back(p);
    }
    void inherit(const Device& d) override {
        const Lens& o = static_cast<const Lens&>(d);
        way_ = o.way_, use = o.use, changes_ = o.changes_ + 1, orders_ = o.orders_;
    }
    // Where the arms of the pendulum before it are.
    void faces(const Device* pendulum, double upper, double lower, double ball1, double ball2) override {
        const float all = static_cast<float>(upper + lower), size = all > 0.0f ? 0.42f / all : 0.0f;
        const auto  ball = [](double kg) { return std::clamp(0.0275f * static_cast<float>(std::cbrt(kg)), 0.015f, 0.046f); };
        if (pendulum != swings_ || size * static_cast<float>(upper) != upper_ || size * static_cast<float>(lower) != lower_ || ball(ball1) != ball_[0] || ball(ball2) != ball_[1]) ++changes_, glances_.clear();
        swings_ = pendulum, upper_ = size * static_cast<float>(upper), lower_ = size * static_cast<float>(lower), ball_[0] = ball(ball1), ball_[1] = ball(ball2);
    }
    bool sees() const { return scene_ != Swing || swings_; }

    // ---- Pictures
    const Retina& sensor() const override { return sensors()[static_cast<size_t>(kind_)]; }
    double        lux() const override { return lux_ + (joined ? 14.0 * flash * near_ * near_ : 0.0); }  // (the board's own light: 14 cd)
    double        dioptres() const override { return near_; }
    unsigned      changes() const override { return changes_; }
    void          look(Picture& to) override {
        const Retina& s = sensor();
        base(0, 0, s.w, s.h, 0.0, to);
        if (scene_ == Swing) swing(to, windowOf(s, 0, 0, s.w, s.h, to), Shot(), true);
    }
    Glance glance(int x, int y, int wide, int high) override {
        for (const Seen4& g : glances_)
            if (g.x == x && g.y == y && g.wide == wide && g.high == high) return g.is;
        Picture small(64, 48, 3);
        base(x, y, wide, high, 0.0, small);
        std::vector<float> all;
        double             sum = 0.0, weights = 0.0;
        for (int j = 0; j < small.h; ++j)
            for (int i = 0; i < small.w; ++i) {
                const U8* const q = small.row(j) + 3 * i;
                const float     l = 0.299f * tones().light[q[0]] + 0.587f * tones().light[q[1]] + 0.114f * tones().light[q[2]];
                const double    a = (i - 31.5) / 32.0, b = (j - 23.5) / 24.0, weight = 3.0 - 2.0 * std::min(1.0, std::hypot(a, b));  // (the middle counts more)
                all.push_back(l), sum += weight * l, weights += weight;
            }
        std::sort(all.begin(), all.end());
        const size_t top = all.size() * 98 / 100;
        double       bright = 0.0;
        for (size_t k = top; k < all.size(); ++k) bright += all[k] / static_cast<double>(all.size() - top);
        const Glance r{std::max(1e-3, sum / weights), std::max(1e-3, bright)};
        if (glances_.size() > 6) glances_.erase(glances_.begin());
        glances_.push_back({x, y, wide, high, r});
        return r;
    }
    void take(const Shot& how, Picture& to) override {
        const Retina& s = sensor();
        use = {how.starts + how.exposure, how.x, how.y, how.wide, how.high, to.w, to.h, how.exposure, how.gain};
        base(how.x, how.y, how.wide, how.high, s.blurs > 0.0 ? s.blurs * std::fabs(how.lens - near_) : 0.0, to);
        if (scene_ == Swing) swing(to, windowOf(s, how.x, how.y, how.wide, how.high, to), how, false);
        expose(how, to);
        if (how.mirrored || how.upsideDown) turn(to, how.mirrored, how.upsideDown);
    }

private:
    struct Pose {
        double t = 0.0;
        float  a = 0.0f, b = 0.0f;  // rad, from hanging down
    };
    struct Seen4 {
        int    x, y, wide, high;
        Glance is;
    };
    struct Kept {  // a picture of what does not move
        int     x = 0, y = 0, wide = 0, high = 0;
        double  blur = 0.0;
        Picture is;
    };
    void changed() { ++changes_, kept_.clear(), glances_.clear(); }
    Pose pose(double t) const { return {t, static_cast<float>(swings_->seen(kAngle)), static_cast<float>(swings_->seen(kAngle2))}; }

    // What stands still before it, as it would be in the best light.
    void base(int x, int y, int wide, int high, double blur, Picture& to) {
        for (const Kept& k : kept_)
            if (k.x == x && k.y == y && k.wide == wide && k.high == high && k.is.w == to.w && k.is.h == to.h && k.blur == blur) return void(to.dots = k.is.dots);
        const Window w = windowOf(sensor(), x, y, wide, high, to);
        switch (scene_) {
            case Sheet: drawSheet(strokes_, to, w); break;
            case Photo:
                if (photo_.w > 0) drawPicture(photo_, static_cast<double>(sensor().w) / sensor().h, to, w);
                else fill(to, 0x5E646B);
                break;
            case Swing: fill(to, kWall); break;
            default: drawChart(to, w); break;
        }
        if (shade_ > 0.0) shade(to, w);
        if (const double dots = blur * to.w / std::max(1, wide); dots > 0.3) soften(to, dots);
        if (kept_.size() > 3) kept_.erase(kept_.begin());
        kept_.push_back({x, y, wide, high, blur, to});
    }
    // A lamp at the upper left: it gets darker towards the lower right.
    void shade(Picture& p, const Window& w) const {
        const auto  aspect = static_cast<float>(sensor().w) / static_cast<float>(sensor().h);
        const auto& light  = tones().light;
        for (int y = 0; y < p.h; ++y) {
            U8* out = p.row(y);
            for (int x = 0; x < p.w; ++x, out += 3) {
                const float far = 0.5f + 0.5f * ((w.u0 + static_cast<float>(x) * w.du) / aspect + w.v0 + static_cast<float>(y) * w.dv), left = 1.0f - static_cast<float>(shade_) * std::clamp(far, 0.0f, 1.0f);
                for (int k = 0; k < 3; ++k) out[k] = numberOf(light[out[k]] * left);
            }
        }
    }
    // Out of focus: each point becomes a spot, so many dots wide. (Two boxes, one after the other, come close to it.)
    static void soften(Picture& p, double dots) {
        const float half = static_cast<float>(0.36 * dots);
        const int   whole = static_cast<int>(half);
        const float rest = half - static_cast<float>(whole), all = 1.0f + 2.0f * half;
        const auto& light = tones().light;
        std::vector<float> in, out;
        const auto  along = [&](int n) {  // of three colours each
            out.assign(in.size(), 0.0f);
            const auto at = [&](int k, int c) { return in[static_cast<size_t>(std::clamp(k, 0, n - 1) * 3 + c)]; };
            for (int c = 0; c < 3; ++c) {
                float sum = 0.0f;
                for (int k = -whole; k <= whole; ++k) sum += at(k, c);
                for (int k = 0; k < n; ++k) {
                    out[static_cast<size_t>(3 * k + c)] = (sum + rest * (at(k - whole - 1, c) + at(k + whole + 1, c))) / all;
                    sum += at(k + whole + 1, c) - at(k - whole, c);
                }
            }
            in.swap(out);
        };
        for (int y = 0; y < p.h; ++y) {
            U8* const row = p.row(y);
            in.resize(static_cast<size_t>(3 * p.w));
            for (size_t k = 0; k < in.size(); ++k) in[k] = light[row[k]];
            along(p.w), along(p.w);
            for (size_t k = 0; k < in.size(); ++k) row[k] = numberOf(in[k]);
        }
        for (int x = 0; x < p.w; ++x) {
            in.resize(static_cast<size_t>(3 * p.h));
            for (int y = 0; y < p.h; ++y)
                for (int c = 0; c < 3; ++c) in[static_cast<size_t>(3 * y + c)] = light[p.row(y)[3 * x + c]];
            along(p.h), along(p.h);
            for (int y = 0; y < p.h; ++y)
                for (int c = 0; c < 3; ++c) p.row(y)[3 * x + c] = numberOf(in[static_cast<size_t>(3 * y + c)]);
        }
    }
    static void turn(Picture& p, bool sideways, bool over) {
        for (int y = 0; y < p.h; ++y) {
            U8* const row = p.row(y);
            if (sideways)
                for (int a = 0, b = p.w - 1; a < b; ++a, --b)
                    for (int c = 0; c < 3; ++c) std::swap(row[3 * a + c], row[3 * b + c]);
        }
        if (over)
            for (int a = 0, b = p.h - 1; a < b; ++a, --b) std::swap_ranges(p.row(a), p.row(a) + 3 * p.w, p.row(b));
    }

    // ---- The pendulum: it moves while a picture is taken, and the rows of a picture are not taken at the same time
    Pose at(double t) const {
        if (way_.empty()) return swings_ ? pose(t) : Pose{};
        if (t <= way_.front().t) return way_.front();
        if (t >= way_.back().t) return way_.back();
        const auto  b = std::lower_bound(way_.begin(), way_.end(), t, [](const Pose& p, double x) { return p.t < x; });
        const auto  a = std::prev(b);
        const float k = static_cast<float>((t - a->t) / std::max(1e-12, b->t - a->t));
        return {t, a->a + k * (b->a - a->a), a->b + k * (b->b - a->b)};
    }
    void swing(Picture& p, const Window& w, const Shot& how, bool now) const {
        const auto&  light = tones().light;
        const auto   ink   = [&](std::uint32_t rgb, float (&c)[3]) {
            for (int k = 0; k < 3; ++k) c[k] = light[rgb >> (16 - 8 * k) & 255];
        };
        float wall[3], colours[5][3];
        ink(kWall, wall);
        const std::uint32_t kAll[5] = {kUpper, kLower, kStand, kUpper, kLower};
        for (int k = 0; k < 5; ++k) ink(kAll[k], colours[k]);
        // The faster it goes, the more moments make up the picture.
        int parts = 1;
        if (!now && how.exposure > 0.0 && !way_.empty()) {
            const Pose  a = at(how.starts), b = at(how.starts + how.exposure);
            const float moves = std::fabs(b.a - a.a) * (upper_ + lower_) + std::fabs(b.b - a.b) * lower_;
            parts = std::clamp(static_cast<int>(moves / w.dot() * 0.7f) + 1, 1, 12);
        }
        std::vector<float> sum(3 * static_cast<size_t>(p.w)), one(sum.size());
        for (int y = 0; y < p.h; ++y) {
            const float  v    = w.v0 + static_cast<float>(y) * w.dv;
            const double late = how.starts + how.read * (v + 0.5);
            int          from = p.w, to = 0;
            for (int k = 0; k < parts; ++k) {
                const Pose  q  = now ? (way_.empty() ? at(0.0) : way_.back()) : at(late + how.exposure * (k + 0.5) / parts);
                const float x1 = upper_ * std::sin(q.a), y1 = upper_ * std::cos(q.a), x2 = x1 + lower_ * std::sin(q.b), y2 = y1 + lower_ * std::cos(q.b);
                const Bar   all[5] = {{0.0f, 0.0f, x1, y1, 0.0085f}, {x1, y1, x2, y2, 0.0085f}, {0.0f, 0.0f, 0.0f, 0.0f, 0.027f}, {x1, y1, x1, y1, ball_[0]}, {x2, y2, x2, y2, ball_[1]}};
                std::pair<int, int> reach[5];
                int                 lo = p.w, hi = 0;
                for (int i = 0; i < 5; ++i) {
                    reach[i] = all[i].reach(v, w, p.w);
                    if (reach[i].first < reach[i].second) lo = std::min(lo, reach[i].first), hi = std::max(hi, reach[i].second);
                }
                if (lo >= hi) continue;
                // (Dots that this moment does not touch get the wall below: 'sum' holds only what differs from it.)
                for (int x = lo; x < hi; ++x)
                    for (int c = 0; c < 3; ++c) one[static_cast<size_t>(3 * x + c)] = wall[c];
                for (int i = 0; i < 5; ++i)
                    for (int x = reach[i].first; x < reach[i].second; ++x) {
                        const float share = all[i].covers(w.u0 + static_cast<float>(x) * w.du, v, w.dot());
                        if (share <= 0.0f) continue;
                        float* const o = &one[static_cast<size_t>(3 * x)];
                        for (int c = 0; c < 3; ++c) o[c] += share * (colours[i][c] - o[c]);
                    }
                for (int x = lo; x < hi; ++x)
                    for (int c = 0; c < 3; ++c) sum[static_cast<size_t>(3 * x + c)] += one[static_cast<size_t>(3 * x + c)] - wall[c];
                from = std::min(from, lo), to = std::max(to, hi);
            }
            U8* const out = p.row(y);
            for (int x = from; x < to; ++x) {  // (in the light that falls there)
                const float here = light[out[3 * x + 1]] / wall[1];
                for (int c = 0; c < 3; ++c) {
                    const float s = std::exchange(sum[static_cast<size_t>(3 * x + c)], 0.0f) / static_cast<float>(parts);
                    if (std::fabs(s) > 1e-4f) out[3 * x + c] = numberOf((wall[c] + s) * here);
                }
            }
        }
    }

    // ---- What becomes of the light in the sensor and behind it
    void expose(const Shot& how, Picture& p) const {
        const Retina& s = sensor();
        const double  k = lux() * s.speed * how.exposure * how.gain;  // (of the range, for a white sheet)
        const double  many = std::max(0.25, static_cast<double>(how.wide) * how.high / (static_cast<double>(p.w) * p.h) / 2.0), electrons = s.holds * many / how.gain, reads = s.noise / s.holds * how.gain / std::sqrt(many);
        std::int32_t  mean[3][256], spread[3][256];
        const double  by[3] = {how.red, 1.0, how.blue};
        const auto    tone = [&](double light) { return std::clamp((Tones::of(std::clamp(light, 0.0, 1.0)) - 0.5) * how.contrast + 0.5 + 0.5 * how.bright, 0.0, 1.0); };
        for (int c = 0; c < 3; ++c)
            for (int v = 0; v < 256; ++v) {
                const double light = tones().light[static_cast<size_t>(v)] * k * by[c], noise = std::sqrt(light * by[c] / electrons + reads * reads * by[c] * by[c]);
                const double out = 255.0 * tone(light), up = tone(light + noise), down = tone(light - noise);
                mean[c][v]   = static_cast<std::int32_t>(std::lround(out * 4096.0)) + 2048;
                spread[c][v] = static_cast<std::int32_t>(std::lround(255.0 * 0.5 * (up - down) * 256.0));
            }
        const std::vector<signed char>& g = grain();
        const int  n = p.w;
        const auto more = static_cast<int>(std::lround(256.0 * how.colours));
        std::uint32_t dice = how.dice * 2654435761u + 12345u;
        for (int y = 0; y < p.h; ++y) {
            dice ^= dice << 13, dice ^= dice >> 17, dice ^= dice << 5;
            U8*                q = p.row(y);
            const signed char* r = g.data() + (dice >> 8 & 0xffff);
            for (int x = 0; x < n; ++x, q += 3, r += 3) {
                if (x % 8192 == 8191) r = g.data() + (dice >> 12 & 0xffff);
                int o[3];
                for (int c = 0; c < 3; ++c) o[c] = (mean[c][q[c]] + spread[c][q[c]] * r[c]) >> 12;
                if (more != 256) {
                    const int grey = (77 * o[0] + 150 * o[1] + 29 * o[2]) >> 8;
                    for (int& c : o) c = grey + ((c - grey) * more >> 8);
                }
                for (int c = 0; c < 3; ++c) q[c] = static_cast<U8>(o[c] < 0 ? 0 : o[c] > 255 ? 255 : o[c]);
            }
        }
    }

    int                 kind_ = -1;
    Scene               scene_ = Sheet;
    double              lux_ = 300.0, near_ = 2.0, shade_ = 0.0;
    std::vector<std::weak_ptr<Print>> orders_;
    std::string         text_, file_;
    std::vector<Stroke> strokes_;
    Picture             photo_;
    unsigned            changes_ = 0;
    std::vector<Kept>   kept_;
    std::vector<Seen4>  glances_;
    const Device*       swings_ = nullptr;
    float               upper_ = 0.0f, lower_ = 0.0f, ball_[2] = {};
    std::deque<Pose>    way_;
};

}  // namespace

std::unique_ptr<Device> makeCamera(const Part& p) { return std::make_unique<Lens>(p); }

// ---- Strokes ----------------------------------------------------------------------------------------------------------------------------------
std::vector<Stroke> strokesOf(const std::string& text) {  // "k60 -120,40 -118,44 ..."
    static const std::string kLetters = "krgbw";
    std::vector<Stroke>      all;
    for (size_t at = 0; at < text.size() && all.size() < 20000;) {
        const size_t end = std::min(text.find('\n', at), text.size());
        if (const size_t ink = kLetters.find(text[at]); ink != std::string::npos) {
            Stroke      s;
            size_t      k = at + 1;
            const auto  number = [&](int& to) {
                const bool below = k < end && text[k] == '-';
                k += below;
                if (k >= end || text[k] < '0' || text[k] > '9') return false;
                int v = 0;
                for (; k < end && text[k] >= '0' && text[k] <= '9'; ++k) v = std::min(100000, v * 10 + text[k] - '0');
                return to = below ? -v : v, true;
            };
            s.ink = static_cast<int>(ink);
            for (int x, y; number(s.width);) {
                while (k < end && text[k] == ' ') {
                    ++k;
                    if (!number(x) || k >= end || text[k] != ',' || (++k, !number(y))) break;
                    s.x.push_back(std::clamp(x, -4000, 4000)), s.y.push_back(std::clamp(y, -4000, 4000));
                }
                break;
            }
            s.width = std::clamp(s.width, 1, 1000);
            if (!s.x.empty()) all.push_back(std::move(s));
        }
        at = end + 1;
    }
    return all;
}
std::string lineOf(const Stroke& s) {
    std::string r = std::string(1, "krgbw"[std::clamp(s.ink, 0, 4)]) + std::to_string(s.width);
    for (size_t k = 0; k < s.x.size(); ++k) r += " " + std::to_string(s.x[k]) + "," + std::to_string(s.y[k]);
    return r;
}

// ---- One picture after the other ------------------------------------------------------------------------------------------------------------------
void Stream::begin(const Retina& s, const SensorMode& m, double now, bool warm) {
    sensor_ = &s, mode_ = m, runs_ = true;
    if (changed_) wish_ = next_, changed_ = false;
    frames_.clear();
    // The sensor is set up, and the first pictures are not shown to anybody: the exposure is still being found.
    clock_ = now + (warm ? 0.06 : 0.12);
    if (!warm) total_ = 0.0, lens_ = 1.0;
}
void Stream::set(const Wish& w, double now) {
    next_ = w, changed_ = true;
    due_  = runs_ ? now + 0.03 : now;  // (what is set counts two pictures later or so)
    if (!runs_) wish_ = next_, changed_ = false;
}
// As libcamera's exposure modes have it: a little longer, then a little more gain, then longer again.
void Stream::divide(double total, Taken& f) const {
    static const double kTimes[3][5] = {{1e-4, 0.01, 0.03, 0.06, 0.066666}, {1e-4, 0.005, 0.01, 0.02, 0.06}, {1e-4, 0.01, 0.03, 0.06, 0.12}}, kGains[5] = {1.0, 2.0, 4.0, 6.0, 8.0};
    const double* const times = kTimes[std::clamp(wish_.program, 0, 2)];
    const double        longest = std::max(1e-4, wish_.longest - 5e-5), least = sensor_->least, most_ = wish_.most > 0.0 ? std::clamp(wish_.most, least, sensor_->most) : sensor_->most;
    double              t = wish_.exposure > 0.0 ? wish_.exposure : times[0], g = std::max(least, wish_.gain > 0.0 ? wish_.gain : kGains[0]);
    for (int k = 1; k < 5 && t * g < total; ++k) {
        if (wish_.exposure <= 0.0) {
            const double most = std::min(longest, times[k]);
            if (most * g >= total) {
                t = total / g;
                break;
            }
            t = most;
        }
        if (wish_.gain <= 0.0) {
            const double most = std::clamp(kGains[k], least, most_);
            if (most * t >= total) {
                g = total / t;
                break;
            }
            g = most;
        }
    }
    f.shot.exposure = std::max(3e-5, t), f.gain = std::clamp(g, least, sensor_->most);
    f.digital       = !sensor_->ribbon || (wish_.exposure > 0.0 && wish_.gain > 0.0) ? 1.0 : std::clamp(total / (f.shot.exposure * f.gain), 1.0, 4.0);  // (an ESP32 leaves that out)
}
Taken& Stream::more(Camera& c) {
    if (changed_ && clock_ >= due_) wish_ = next_, changed_ = false;
    Taken f;
    f.number = count_++;
    Shot& s = f.shot;
    const auto fits = [&](int from, int size, int all) { return std::clamp(from, 0, std::max(0, all - size)); };
    s.wide = wish_.wide > 0 ? std::min(wish_.wide, sensor_->w) : mode_.wide, s.high = wish_.wide > 0 ? std::min(wish_.high, sensor_->h) : mode_.high;
    s.x = fits(wish_.wide > 0 ? wish_.x : mode_.x, s.wide, sensor_->w), s.y = fits(wish_.wide > 0 ? wish_.y : mode_.y, s.high, sensor_->h);
    // How bright is it, and how bright should it be?
    const Glance g      = c.glance(s.x, s.y, s.wide, s.high);
    const double lux    = std::max(1e-3, c.lux()) * sensor_->speed;
    const double target = std::max(0.16 / g.mean, 0.5 / g.top) * std::exp2(wish_.steps) / lux;
    if (total_ <= 0.0) total_ = target;
    else total_ += (target - total_) * (total_ > 0.8 * target && total_ < 1.2 * target ? 0.447 : 0.2);
    f.steady = std::fabs(total_ - target) < 0.05 * target;
    divide(total_, f);
    s.gain = f.gain * f.digital;
    s.red = wish_.red > 0.0 ? wish_.red / sensor_->red : 1.0, s.blue = wish_.blue > 0.0 ? wish_.blue / sensor_->blue : 1.0;
    s.bright = wish_.bright, s.contrast = wish_.contrast, s.colours = wish_.colours, s.mirrored = wish_.mirrored, s.upsideDown = wish_.upsideDown;
    // Focus: its lens takes a third of a second or so.
    f.lasts = std::max({wish_.shortest, 1.0 / mode_.hertz, s.exposure + 5e-5});
    if (sensor_->blurs > 0.0) {
        const bool   seeks = wish_.focus == 2 || (wish_.focus == 1 && refocuses >= 0.0);
        const double to    = wish_.focus == 0 ? wish_.lens : seeks ? c.dioptres() : lens_, step = 12.0 * f.lasts;  // dioptres
        lens_ += std::clamp(to - lens_, -step, step);
        f.focus = wish_.focus == 0 ? 0 : std::fabs(to - lens_) > 0.02 ? 1 : seeks ? 2 : 0;
        s.lens  = lens_;
    }
    s.read   = sensor_->ribbon ? 0.97 / mode_.hertz * s.high / std::max(1, mode_.high) : 0.97 * std::max(wish_.shortest, 1.0 / mode_.hertz);
    s.starts = clock_ - s.exposure;
    s.dice   = static_cast<std::uint32_t>(f.number) + 1u;
    f.ready  = clock_ + s.read + (sensor_->ribbon ? 0.008 : 0.001);
    clock_ += f.lasts;
    frames_.push_back(f);
    if (frames_.size() > 12) frames_.pop_front();
    return frames_.back();
}
Taken Stream::newest(Camera& c, double now, long long after) {
    while (frames_.empty() || frames_.back().ready <= now || frames_.back().number <= after) more(c);
    for (size_t k = frames_.size(); k-- > 0;)
        if (frames_[k].ready <= now && frames_[k].number > after) return frames_[k];
    for (const Taken& f : frames_)
        if (f.number > after) return f;
    return frames_.back();
}
const Taken* Stream::given(long long number) const {
    for (const Taken& f : frames_)
        if (f.number == number) return &f;
    return nullptr;
}
Taken Stream::first(Camera& c, double since, long long after) {
    for (;;) {
        for (const Taken& f : frames_)
            if (f.number > after && f.shot.starts + f.shot.exposure >= since) return f;
        more(c);
    }
}

// ---- The buffers of an ESP32's driver -------------------------------------------------------------------------------------------------------------
void Buffers::begin(int count, bool latest, int w, int h, double now) {
    waiting_.clear();
    count_ = std::clamp(count, 1, 8), latest_ = latest && count_ > 1, lent_ = 0, w_ = w, h_ = h, since_ = now, last_ = -1;
}
// The next picture goes into a buffer that is free, and stays there until the program takes it.
void Buffers::fill(Stream& s, Camera& c, double now) {
    One o;
    o.f     = s.first(c, now, waiting_.empty() ? last_ : waiting_.back().f.number);
    o.print = std::make_shared<Print>(Print{o.f.shot, w_, h_, Picture()});
    c.order(o.print);
    waiting_.push_back(std::move(o));
}
const Buffers::One* Buffers::front(Stream& s, Camera& c, double now) {
    const int mine = count_ - lent_;
    if (mine <= 0) return nullptr;
    if (!latest_ || mine == 1) {
        while (static_cast<int>(waiting_.size()) < mine) fill(s, c, since_);
        return &waiting_.front();
    }
    // One is always being filled; of the others the oldest makes room for what is newer.
    s.newest(c, now, last_);  // (and no further: this is asked again and again)
    for (const Taken& f : s.last())
        if (f.number > (waiting_.empty() ? last_ : waiting_.back().f.number) && f.shot.starts + f.shot.exposure >= since_) waiting_.push_back({f, nullptr});
    const auto ready = [&](size_t k) { return k < waiting_.size() && waiting_[k].f.ready <= now; };
    while (ready(static_cast<size_t>(std::min(count_ - 1, mine - 1)))) waiting_.pop_front();
    return waiting_.empty() ? nullptr : &waiting_.front();
}
Buffers::One Buffers::give(Stream& s, Camera& c, double now) {
    One one = std::move(waiting_.front());
    waiting_.pop_front();
    ++lent_, last_ = one.f.number;
    if (latest_ && count_ - lent_ == 1) {  // the last free buffer keeps what comes into it next
        waiting_.resize(std::min<size_t>(waiting_.size(), 1));
        since_ = now;
        if (waiting_.empty()) fill(s, c, now);
        else if (!waiting_[0].print) waiting_[0].print = std::make_shared<Print>(Print{waiting_[0].f.shot, w_, h_, Picture()}), c.order(waiting_[0].print);
    }
    return one;
}
void Buffers::back(Stream& s, Camera& c, double now) {
    if (lent_ <= 0) return;
    --lent_, since_ = now;
    if (!latest_ || count_ - lent_ == 1) fill(s, c, now);
}

}  // namespace ckt
