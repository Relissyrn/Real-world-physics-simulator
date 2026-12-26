// =============================================================================
//  circuit/camera_python.cpp  -  cameras and pictures for the programs
// =============================================================================
//  The module _camera, on which picamera2 and esp_camera stand (books_camera.cpp), and what
//  PIL and cv2 need to read, write and show pictures.
// =============================================================================
#include "arrays.hpp"
#include "camera.hpp"
#include "windows.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace ckt {
namespace {

struct Film : Gadget {  // a camera that a program uses
    int          which = 0;
    Stream       stream;
    Stream::Wish wish;
    double       stopped = -1e300, lost = -1.0;  // since when there has been no camera at its cable; -2: that has been told
    Buffers      pool;                           // an ESP32's, their pictures' size, and those that the program has
    int          w = 0, h = 0;
    std::map<long long, Buffers::One> lent;
    Film() : Gadget(Thing::Film, "Stream") {}
};
Film& filmOf(const Call& c) { return *static_cast<Film*>(c.self.o); }

Value tupleOf(Machine& m, std::vector<Value> v) { return m.list(std::move(v), Sort::Tuple); }

// found(): of each camera (key, name, dots across, down, nm, for a Raspberry Pi, it can focus, least gain, most gain, how red and blue are amplified, its modes)
Did cFound(Call& c) {
    std::vector<Value> all;
    for (int k = 0;; ++k) {
        const Camera* const at = c.m.pins.camera(k);
        if (!at) break;
        const Retina&      s = at->sensor();
        std::vector<Value> modes;
        for (const SensorMode& m : s.modes) modes.push_back(tupleOf(c.m, {Value::of(m.w), Value::of(m.h), Value::of(m.x), Value::of(m.y), Value::of(m.wide), Value::of(m.high), Value::of(m.hertz)}));
        all.push_back(tupleOf(c.m, {c.m.str(s.key), c.m.str(s.name), Value::of(s.w), Value::of(s.h), Value::of(s.cell), Value::of(s.ribbon), Value::of(s.blurs > 0.0), Value::of(s.least), Value::of(s.most),
                                    Value::of(s.red), Value::of(s.blue), c.m.list(std::move(modes))}));
    }
    return c.give(c.m.list(std::move(all)));
}
Did cStream(Call& c) {
    Film* const f = c.m.make<Film>();
    f->which      = static_cast<int>(c.whole(0, "which", 0));
    return c.give(Value::of(static_cast<Object*>(f)));
}

// ---- The camera runs -----------------------------------------------------------------------------------------------------------------------
Did fStart(Call& c) {  // start(mode)
    Film&         f  = filmOf(c);
    Camera* const at = c.m.pins.camera(f.which);
    if (!at) return c.raise("RuntimeError", "Failed to start camera: its ribbon is not connected any more");
    const Retina& s    = at->sensor();
    const auto    mode = static_cast<size_t>(std::clamp(c.whole(0, "mode", 0), 0ll, static_cast<long long>(s.modes.size()) - 1));
    f.stream.begin(s, s.modes[mode], c.f.clock, c.f.clock - f.stopped < 3.0);
    c.m.pins.streams(s.amps, c.f.clock), c.m.acted(c.f.clock);
    return c.nothing();
}
Did fStop(Call& c) {
    Film& f = filmOf(c);
    if (f.stream.runs()) f.stream.stop(), f.stopped = c.f.clock, c.m.pins.streams(0.0, c.f.clock), c.m.acted(c.f.clock);
    return c.nothing();
}
Did fWish(Call& c) {  // wish(name, value ...): what the camera is to do; 0: it decides itself
    Film&         f = filmOf(c);
    Stream::Wish& w = f.wish;
    for (int k = 0; k + 1 < c.n; k += 2) {
        const std::string name = c.pos[k].is(Sort::Str) ? static_cast<Str*>(c.pos[k].o)->s : "";
        const double      v    = c.num(k + 1, "value", 0.0);
        const struct {
            const char* name;
            double*     real;
            int*        whole;
            bool*       yes;
        } kAll[] = {{"exposure", &w.exposure, nullptr, nullptr}, {"gain", &w.gain, nullptr, nullptr}, {"red", &w.red, nullptr, nullptr}, {"blue", &w.blue, nullptr, nullptr},
                    {"shortest", &w.shortest, nullptr, nullptr}, {"longest", &w.longest, nullptr, nullptr}, {"steps", &w.steps, nullptr, nullptr}, {"bright", &w.bright, nullptr, nullptr},
                    {"contrast", &w.contrast, nullptr, nullptr}, {"colours", &w.colours, nullptr, nullptr}, {"lens", &w.lens, nullptr, nullptr}, {"focus", nullptr, &w.focus, nullptr},
                    {"most", &w.most, nullptr, nullptr}, {"x", nullptr, &w.x, nullptr}, {"y", nullptr, &w.y, nullptr}, {"wide", nullptr, &w.wide, nullptr}, {"high", nullptr, &w.high, nullptr}, {"program", nullptr, &w.program, nullptr},
                    {"mirrored", nullptr, nullptr, &w.mirrored}, {"upsideDown", nullptr, nullptr, &w.upsideDown}};
        for (const auto& a : kAll) {
            if (name != a.name) continue;
            if (a.real) *a.real = v;
            if (a.whole) *a.whole = static_cast<int>(std::clamp(v, -1e6, 1e6));
            if (a.yes) *a.yes = v != 0.0;
        }
        if (name == "seek") f.stream.refocuses = v != 0.0 ? c.f.clock : -1.0;
    }
    f.stream.set(w, c.f.clock);
    return c.nothing();
}
// next(after): waits for a picture that is newer than that one, and tells about it:
// (number, ns since it began, exposure s, gain, digital gain, until the next one s, red, blue, lens, focus, x, y, wide, high, steady, lux)
Did fNext(Call& c) {
    Film& f = filmOf(c);
    if (!f.stream.runs()) return c.raise("RuntimeError", "the camera does not run");
    Camera* const at = c.m.pins.camera(f.which);
    if (!at) {  // somebody has pulled its ribbon: nothing comes any more, and after a second libcamera complains
        if (f.lost == -1.0) f.lost = c.f.clock;
        if (f.lost >= 0.0 && c.f.clock > f.lost + 1.0) {
            f.lost = -2.0;
            char when[80];
            std::snprintf(when, sizeof when, "[%d:%02d:%012.9f] [1214] ERROR RPI pipeline_base.cpp:", static_cast<int>(c.f.clock / 3600.0), static_cast<int>(std::fmod(c.f.clock, 3600.0) / 60.0), std::fmod(c.f.clock, 60.0));
            c.m.print(std::string(when) + "1494 Camera frontend has timed out!\n" + when + "1495 Please check that your camera sensor connector is attached securely.\n" + when +
                      "1496 Alternatively, try another cable and/or sensor.\n");
        }
        return waits(c.m, c.f, c.f.clock + 0.1), Did::Again;
    }
    f.lost = -1.0;
    const Taken r = f.stream.newest(*at, c.f.clock, c.whole(0, "after", -1));
    if (!waits(c.m, c.f, r.ready) || c.m.pins.seen() < c.f.clock) return Did::Again;
    const Shot&   s = r.shot;
    const Retina& k = at->sensor();
    return c.give(tupleOf(c.m, {Value::of(r.number), Value::of(static_cast<long long>(s.starts * 1e9)), Value::of(s.exposure), Value::of(r.gain), Value::of(r.digital), Value::of(r.lasts), Value::of(s.red * k.red),
                                Value::of(s.blue * k.blue), Value::of(s.lens), Value::of(r.focus), Value::of(s.x), Value::of(s.y), Value::of(s.wide), Value::of(s.high), Value::of(r.steady), Value::of(at->lux())}));
}
// picture(number, w, h, order): "BGR", "RGB", "RGBA", "BGRA", "YUV420", "GREY"; an array
Did fPicture(Call& c) {
    Film&              f = filmOf(c);
    const Taken* const r = f.stream.given(c.whole(0, "number", 0));
    const int          w = static_cast<int>(std::clamp(c.whole(1, "w", 640), 16ll, 8192ll)), h = static_cast<int>(std::clamp(c.whole(2, "h", 480), 16ll, 8192ll));
    const Value* const o = c.get(3, "order");
    const std::string  order = o && o->is(Sort::Str) ? static_cast<Str*>(o->o)->s : "BGR";
    c.m.hold(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
    Picture p(w, h, 3);
    if (Camera* const at = c.m.pins.camera(f.which); at && r) at->take(r->shot, p);
    c.m.reckon(0.5 * w * h);
    const auto   W = static_cast<size_t>(w), H = static_cast<size_t>(h), n = W * H;
    const auto   from = [&](size_t k) { return p.dots.data() + 3 * k; };
    if (order == "YUV420" || order == "GREY") {
        const bool  whole = order[0] == 'Y';
        const Value v     = newArray(c.m, Number::U8, {whole ? h * 3ll / 2 : h, w});
        auto* const to    = reinterpret_cast<unsigned char*>(arrayOf(v).at());
        for (size_t k = 0; k < n; ++k) to[k] = static_cast<unsigned char>((19595 * from(k)[0] + 38470 * from(k)[1] + 7471 * from(k)[2] + 32768) >> 16);
        for (size_t y = 0; whole && y + 1 < H; y += 2)
            for (size_t x = 0; x + 1 < W; x += 2) {
                int s[3] = {};
                for (size_t k : {y * W + x, y * W + x + 1, (y + 1) * W + x, (y + 1) * W + x + 1})
                    for (size_t i = 0; i < 3; ++i) s[i] += from(k)[i];
                const size_t at = y / 2 * (W / 2) + x / 2;
                to[n + at]          = static_cast<unsigned char>(std::clamp((-11059 * s[0] - 21709 * s[1] + 32768 * s[2] + (1 << 17)) / (1 << 18) + 128, 0, 255));
                to[n + n / 4 + at]  = static_cast<unsigned char>(std::clamp((32768 * s[0] - 27439 * s[1] - 5329 * s[2] + (1 << 17)) / (1 << 18) + 128, 0, 255));
            }
        return c.give(v);
    }
    const size_t each = order.size() == 4 ? 4 : 3, red = order[0] == 'R' ? 0 : 2;
    const Value  v    = newArray(c.m, Number::U8, {h, w, static_cast<long long>(each)});
    auto*        to   = reinterpret_cast<unsigned char*>(arrayOf(v).at());
    for (size_t k = 0; k < n; ++k, to += each) {
        const unsigned char* const q = from(k);
        to[red] = q[0], to[1] = q[1], to[2 - red] = q[2];
        if (each == 4) to[3] = 255;
    }
    return c.give(v);
}
Did fRuns(Call& c) { return c.give(Value::of(filmOf(c).stream.runs())); }

// ---- What an ESP32's driver makes of them -----------------------------------------------------------------------------------------------------
// Pictures as bytes. RGB565: the byte with the red comes first; RGB888: blue comes first, as Espressif's functions have it.
std::string packed(const Picture& p, const std::string& as, int quality) {
    if (as == "JPEG") return jpegOf(p, quality, false);
    if (as == "BMP") return bmpOf(p);
    const size_t n = static_cast<size_t>(p.w) * static_cast<size_t>(p.h), each = static_cast<size_t>(p.each);
    std::string  r;
    r.resize(as == "GREY" ? n : as == "RGB888" ? 3 * n : 2 * n);
    auto*      o    = reinterpret_cast<unsigned char*>(r.data());
    const auto of   = [&](size_t k, int i) { return static_cast<int>(p.dots[k * each + (each == 1 ? 0 : static_cast<size_t>(i))]); };
    const auto grey = [&](size_t k) { return each == 1 ? of(k, 0) : (77 * of(k, 0) + 150 * of(k, 1) + 29 * of(k, 2) + 128) >> 8; };
    const auto byte = [](int v) { return static_cast<unsigned char>(std::clamp(v, 0, 255)); };
    if (as == "GREY")
        for (size_t k = 0; k < n; ++k) o[k] = byte(grey(k));
    else if (as == "RGB888")
        for (size_t k = 0; k < n; ++k) o[3 * k] = byte(of(k, 2)), o[3 * k + 1] = byte(of(k, 1)), o[3 * k + 2] = byte(of(k, 0));
    else if (as == "RGB565")
        for (size_t k = 0; k < n; ++k) o[2 * k] = byte((of(k, 0) & 0xF8) | of(k, 1) >> 5), o[2 * k + 1] = byte((of(k, 1) << 3 & 0xE0) | of(k, 2) >> 3);
    else  // YUV422: two dots share their colour
        for (size_t k = 0; k + 1 < n; k += 2) {
            const int a = grey(k), b = grey(k + 1), red = (of(k, 0) + of(k + 1, 0)) / 2, blue = (of(k, 2) + of(k + 1, 2)) / 2, mean = (a + b) / 2;
            o[2 * k] = byte(a), o[2 * k + 1] = byte(((blue - mean) * 145 >> 8) + 128), o[2 * k + 2] = byte(b), o[2 * k + 3] = byte(((red - mean) * 183 >> 8) + 128);
        }
    return r;
}
// The way back; a JPEG has its size in it. False: too few bytes, or something is wrong with them.
bool unpacked(const std::string& s, const std::string& from, int w, int h, Picture& p) {
    std::string why;
    if (from == "JPEG") return readPicture(s, p, why) && (p.each == 3 || (p = withEach(p, 3), true));
    const size_t n = static_cast<size_t>(std::max(0, w)) * static_cast<size_t>(std::max(0, h));
    if (n == 0 || s.size() < (from == "GREY" ? n : from == "RGB888" ? 3 * n : 2 * n)) return false;
    p                = Picture(w, h, 3);
    const auto* in   = reinterpret_cast<const unsigned char*>(s.data());
    const auto  byte = [](int v) { return static_cast<unsigned char>(std::clamp(v, 0, 255)); };
    for (size_t k = 0; k < n; ++k) {
        unsigned char* const o = &p.dots[3 * k];
        if (from == "GREY") o[0] = o[1] = o[2] = in[k];
        else if (from == "RGB888") o[0] = in[3 * k + 2], o[1] = in[3 * k + 1], o[2] = in[3 * k];
        else if (from == "RGB565") o[0] = in[2 * k] & 0xF8, o[1] = byte((in[2 * k] & 7) << 5 | (in[2 * k + 1] & 0xE0) >> 3), o[2] = byte((in[2 * k + 1] & 0x1F) << 3);
        else {
            const size_t two = k & ~static_cast<size_t>(1);
            const int    y = in[2 * k], u = in[2 * two + 1] - 128, v = in[2 * two + 3] - 128;
            o[0] = byte(y + (359 * v >> 8)), o[1] = byte(y - ((88 * u + 183 * v) >> 8)), o[2] = byte(y + (454 * u >> 8));
        }
    }
    return true;
}
// Bytes for MicroPython, an array of numbers for a sketch.
Value bytesFor(Machine& m, const std::string& s, bool numbers) {
    if (!numbers) return m.data(s);
    std::vector<Value> all(s.size());
    for (size_t k = 0; k < s.size(); ++k) all[k] = Value::of(static_cast<int>(static_cast<unsigned char>(s[k])));
    const Value v = m.list(std::move(all));
    static_cast<List*>(v.o)->fixed = true;
    return v;
}
bool bytesIn(const Value* v, long long most, std::string& s) {
    if (v && v->is(Sort::Bytes)) s = static_cast<Bytes*>(v->o)->text();
    else if (v && v->is(Sort::List)) {
        const std::vector<Value>& all = static_cast<List*>(v->o)->v;
        s.resize(std::min(all.size(), static_cast<size_t>(std::max(0ll, most))));
        for (size_t k = 0; k < s.size(); ++k) s[k] = static_cast<char>(all[k].i);
    } else return false;
    if (most >= 0 && s.size() > static_cast<size_t>(most)) s.resize(static_cast<size_t>(most));
    return true;
}
std::string wordIn(const Value* v) { return v && v->is(Sort::Str) ? static_cast<Str*>(v->o)->s : std::string(); }

Did fPool(Call& c) {  // pool(how many buffers, the newest pictures?, w, h): from now on they are filled
    Film& f = filmOf(c);
    f.w = static_cast<int>(std::clamp(c.whole(2, "w", 320), 16ll, 1600ll)), f.h = static_cast<int>(std::clamp(c.whole(3, "h", 240), 16ll, 1200ll));
    f.pool.begin(static_cast<int>(std::clamp(c.whole(0, "buffers", 1), 1ll, 8ll)), c.yes(1, "latest", false), f.w, f.h, c.f.clock);
    f.lent.clear();
    if (Camera* const at = c.m.pins.camera(f.which); at && f.stream.runs()) f.pool.front(f.stream, *at, c.f.clock);
    return c.nothing();
}
Did fGet(Call& c) {  // get(seconds): waits for the next picture: (its number, µs since the board got power); None: none came
    Film& f = filmOf(c);
    if (c.f.stage == 0) c.f.stage = 1, c.f.since = c.f.clock;
    const double                until = c.f.since + c.num(0, "seconds", 4.0);
    Camera* const               at    = c.m.pins.camera(f.which);
    const Buffers::One* const   o     = at && f.stream.runs() ? f.pool.front(f.stream, *at, c.f.clock) : nullptr;
    if (!o || o->f.ready > c.f.clock) {
        if (c.f.clock >= until) return c.f.stage = 0, c.nothing();
        waits(c.m, c.f, std::min(until, o ? o->f.ready : c.f.clock + 0.02));
        return Did::Again;
    }
    if (c.m.pins.seen() < c.f.clock) return Did::Again;
    c.f.stage        = 0;
    Buffers::One one = f.pool.give(f.stream, *at, c.f.clock);
    if (!one.print) one.print = std::make_shared<Print>(Print{one.f.shot, f.w, f.h, Picture()});
    if (one.print->is.w == 0) one.print->is = Picture(f.w, f.h, 3), at->take(one.print->how, one.print->is);
    const long long n = one.f.number;
    c.m.hold(one.print->is.dots.size());
    f.lent[n] = std::move(one);
    return c.give(tupleOf(c.m, {Value::of(n), Value::of(static_cast<long long>((f.lent[n].f.shot.starts + f.lent[n].f.shot.exposure) * 1e6))}));
}
// data(number, as what, quality 1 ... 100, effect, coloured bars instead?, an array for a sketch?)
Did fData(Call& c) {
    Film&      f  = filmOf(c);
    const auto it = f.lent.find(c.whole(0, "number", -1));
    if (it == f.lent.end()) return c.raise("RuntimeError", "this picture has been given back already");
    Picture       p      = it->second.print->is;
    const int     effect = static_cast<int>(c.whole(3, "effect", 0));
    if (c.yes(4, "bars", false)) {
        static const unsigned char kBars[8][3] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0}, {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0}};
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x) std::copy_n(kBars[8 * x / p.w], 3, p.row(y) + 3 * x);
    }
    if (effect > 0 && effect < 7) {  // as the sensor makes them: its brightness, and one colour for all
        static const int kTints[7][2] = {{0, 0}, {0, 0}, {0, 0}, {-64, 64}, {-64, -64}, {32, -64}, {-64, 38}};  // blue and red, less the brightness
        for (size_t k = 0; k + 2 < p.dots.size(); k += 3) {
            unsigned char* const q = &p.dots[k];
            if (effect == 1) {
                for (int i = 0; i < 3; ++i) q[i] = static_cast<unsigned char>(255 - q[i]);
                continue;
            }
            const int y = (77 * q[0] + 150 * q[1] + 29 * q[2] + 128) >> 8, u = kTints[effect][0], v = kTints[effect][1];
            q[0] = static_cast<unsigned char>(std::clamp(y + (359 * v >> 8), 0, 255));
            q[1] = static_cast<unsigned char>(std::clamp(y - ((88 * u + 183 * v) >> 8), 0, 255));
            q[2] = static_cast<unsigned char>(std::clamp(y + (454 * u >> 8), 0, 255));
        }
    }
    const std::string s = packed(p, wordIn(c.get(1, "as")), static_cast<int>(std::clamp(c.whole(2, "quality", 80), 1ll, 100ll)));
    return c.give(bytesFor(c.m, s, c.yes(5, "numbers", false)));
}
Did fBack(Call& c) {  // back(number): the buffer is free again
    Film&         f  = filmOf(c);
    Camera* const at = c.m.pins.camera(f.which);
    if (f.lent.erase(c.whole(0, "number", -1)) > 0 && at && f.stream.runs()) f.pool.back(f.stream, *at, c.f.clock);
    return c.nothing();
}
// turn(bytes, how many of them, w, h, from what, to what, quality, array to write into or none): from one form into another: (w, h, the bytes, or how many
// have been written); None: that was no picture
Did cTurn(Call& c) {
    const Value* const into = c.get(7, "into");
    const std::string  from = wordIn(c.get(4, "from")), to = wordIn(c.get(5, "to"));
    std::string        s;
    Picture            p;
    if (!bytesIn(c.get(0, "data"), c.whole(1, "size", -1), s) || !unpacked(s, from, static_cast<int>(c.whole(2, "w", 0)), static_cast<int>(c.whole(3, "h", 0)), p)) return c.nothing();
    c.m.reckon(((from == "JPEG" ? 10.0 : 1.0) + (to == "JPEG" ? 20.0 : 1.0)) * p.w * p.h);
    s = packed(p, to, static_cast<int>(std::clamp(c.whole(6, "quality", 80), 1ll, 100ll)));
    if (into && into->is(Sort::List)) {
        std::vector<Value>& all = static_cast<List*>(into->o)->v;
        if (all.size() < s.size()) return c.raise("IndexError", "the picture has " + std::to_string(s.size()) + " bytes as " + to + ", and the array " + std::to_string(all.size()) + " (a real board would overwrite other memory)");
        for (size_t k = 0; k < s.size(); ++k) all[k] = Value::of(static_cast<int>(static_cast<unsigned char>(s[k])));
        return c.give(tupleOf(c.m, {Value::of(p.w), Value::of(p.h), Value::of(static_cast<long long>(s.size()))}));
    }
    return c.give(tupleOf(c.m, {Value::of(p.w), Value::of(p.h), bytesFor(c.m, s, c.get(0, "data")->is(Sort::List))}));
}

// ---- Files of pictures -----------------------------------------------------------------------------------------------------------------------
// A picture from an array of bytes (rows, columns, 1, 3 or 4 of them for each dot), or from bytes with its size. order "BGR": blue comes first.
bool pictureIn(Call& c, const Value* v, int w, int h, int each, bool blueFirst, Picture& p) {
    if (v && v->is(Sort::Array)) {
        const Array& a = arrayOf(*v);
        if (a.kind != Number::U8 || a.shape.size() < 2 || a.shape.size() > 3 || a.shape[0] < 1 || a.shape[1] < 1 || a.count() > 4 * kMostDots) return false;
        each = a.shape.size() == 3 ? static_cast<int>(a.shape[2]) : 1, w = static_cast<int>(a.shape[1]), h = static_cast<int>(a.shape[0]);
        if (each != 1 && each != 3 && each != 4) return false;
        const Value dense = densely(c.m, *v);
        p                 = Picture(w, h, each);
        std::memcpy(p.dots.data(), arrayOf(dense).at(), p.dots.size());
    } else if (v && v->is(Sort::Bytes) && w > 0 && h > 0 && (each == 1 || each == 3 || each == 4)) {
        const Bytes& b = *static_cast<Bytes*>(v->o);
        p              = Picture(w, h, each);
        if (b.size() < p.dots.size()) return false;
        std::memcpy(p.dots.data(), b.data(), p.dots.size());
    } else return false;
    if (blueFirst && each > 1)
        for (size_t k = 0; k + 2 < p.dots.size(); k += static_cast<size_t>(each)) std::swap(p.dots[k], p.dots[k + 2]);
    return true;
}
// encode(kind, picture, w, h, each, blue first, quality, all colours)
Did cEncode(Call& c) {
    const Value* const k    = c.get(0, "kind");
    const std::string  kind = k && k->is(Sort::Str) ? static_cast<Str*>(k->o)->s : "";
    Picture            p;
    if (!pictureIn(c, c.get(1, "picture"), static_cast<int>(c.whole(2, "w", 0)), static_cast<int>(c.whole(3, "h", 0)), static_cast<int>(c.whole(4, "each", 0)), c.yes(5, "blue_first", false), p))
        return c.raise("ValueError", "this is no picture of bytes");
    const bool jpeg = kind == "JPEG";
    c.m.reckon((jpeg ? 25.0 : kind == "PNG" ? 60.0 : 2.0) * p.w * p.h * (p.each == 1 ? 0.5 : 1.0));
    return c.give(c.m.data(jpeg ? jpegOf(p, static_cast<int>(c.whole(6, "quality", 75)), c.yes(7, "fine", false)) : kind == "PNG" ? pngOf(p) : kind == "BMP" ? bmpOf(p) : ppmOf(p)));
}
// decode(bytes, grey, upright, blue first): (kind, w, h, each, an array), or a text that says what is wrong
Did cDecode(Call& c) {
    const Value* const v = c.get(0, "data");
    std::string        s, why;
    if (v && v->is(Sort::Array) && arrayOf(*v).kind == Number::U8) {
        const Value dense = densely(c.m, *v);
        s.assign(arrayOf(dense).at(), static_cast<size_t>(arrayOf(dense).count()));
    } else if (v && v->is(Sort::Bytes)) s = static_cast<Bytes*>(v->o)->text();
    else return c.raise("TypeError", "a bytes-like object is required");
    Picture p;
    if (!readPicture(s, p, why, c.yes(1, "grey", false))) return c.give(c.m.str(why));
    if (c.yes(2, "upright", false)) p = upright(p);
    if (c.yes(3, "blue_first", false) && p.each > 1)
        for (size_t k = 0; k + 2 < p.dots.size(); k += static_cast<size_t>(p.each)) std::swap(p.dots[k], p.dots[k + 2]);
    c.m.reckon(20.0 * p.w * p.h);
    const Value a = p.each == 1 ? newArray(c.m, Number::U8, {p.h, p.w}) : newArray(c.m, Number::U8, {p.h, p.w, p.each});
    std::memcpy(arrayOf(a).at(), p.dots.data(), p.dots.size());
    return c.give(tupleOf(c.m, {c.m.str(pictureKind(s)), Value::of(p.w), Value::of(p.h), Value::of(p.each), a}));
}

// ---- Windows ------------------------------------------------------------------------------------------------------------------------------------
Did cKind(Call& c) {  // kind(bytes): "JPEG" ..., or None
    const Value* const v = c.get(0, "data");
    const char* const  k = v && v->is(Sort::Bytes) ? pictureKind(static_cast<Bytes*>(v->o)->text()) : nullptr;
    return k ? c.give(c.m.str(k)) : c.nothing();
}
Did cShow(Call& c) {  // show(title, picture, blue first); of bytes also w, h, each
    const Value* const t = c.get(0, "title");
    const std::string  title = t && t->is(Sort::Str) ? static_cast<Str*>(t->o)->s : "";
    Picture            p;
    if (!pictureIn(c, c.get(1, "picture"), static_cast<int>(c.whole(3, "w", 0)), static_cast<int>(c.whole(4, "h", 0)), static_cast<int>(c.whole(5, "each", 0)), c.yes(2, "blue_first", false), p)) return c.raise("ValueError", "this is no picture of bytes");
    c.m.reckon(0.5 * p.w * p.h);
    if (p.each == 4) p = withEach(p, 3);
    c.m.windows.show(title, std::move(p));
    return c.nothing();
}
Did cHide(Call& c) {  // hide(title), or all of them
    const Value* const t = c.get(0, "title");
    return c.give(Value::of(t && t->is(Sort::Str) ? c.m.windows.hide(static_cast<Str*>(t->o)->s) : c.m.windows.hide()));
}
Did cIsShown(Call& c) {  // shown(title): is it there? shown(): is any?
    const Value* const t = c.get(0, "title");
    return c.give(Value::of(t && t->is(Sort::Str) ? c.m.windows.shows(static_cast<Str*>(t->o)->s) : !c.m.windows.all().empty()));
}
Did cOpen(Call& c) {  // open(title): a window without a picture; open(title, says): something else stands above it; open(title, None, True): it listens to the mouse
    const Value* const t = c.get(0, "title"), * const says = c.get(1, "says");
    Shown* const       w = t && t->is(Sort::Str) ? c.m.windows.open(static_cast<Str*>(t->o)->s) : nullptr;
    if (w && says && says->is(Sort::Str)) w->says = static_cast<Str*>(says->o)->s;
    if (w && c.n > 2) w->listens = c.yes(2, "listens", false);
    return c.nothing();
}
Did cSlider(Call& c) {  // slider(title, name): (where it is, least, most), or None; slider(title, name, at, least, most, tells) makes or changes it
    const Value* const t = c.get(0, "title"), * const n = c.get(1, "name");
    Shown* const       w = t && n && t->is(Sort::Str) && n->is(Sort::Str) ? c.m.windows.find(static_cast<Str*>(t->o)->s) : nullptr;
    if (!w) return c.nothing();
    const std::string& name = static_cast<Str*>(n->o)->s;
    auto               s = std::find_if(w->sliders.begin(), w->sliders.end(), [&](const Slider& x) { return x.name == name; });
    if (c.n > 4) {
        if (s == w->sliders.end() && w->sliders.size() < 24) w->sliders.emplace_back(), s = std::prev(w->sliders.end()), s->name = name;
        if (s != w->sliders.end()) {
            const auto whole = [&c](int k, const char* what) { return static_cast<int>(std::clamp(c.whole(k, what, 0), -1000000000ll, 1000000000ll)); };
            s->least = whole(3, "least"), s->most = std::max(s->least, whole(4, "most")), s->at = std::clamp(whole(2, "at"), s->least, s->most), s->tells = c.yes(5, "tells", false);
        }
    }
    if (s == w->sliders.end()) return c.nothing();
    return c.give(c.m.list({Value::of(s->at), Value::of(s->least), Value::of(s->most)}, Sort::Tuple));
}
Did cKey(Call& c) {  // key(seconds): waits for a key, 0: for ever; -1: none came; (title, slider, what, x, y, flags): somebody did something else there
    const double wait = c.num(0, "seconds", 0.0);
    if (c.f.stage == 0) c.f.stage = 1, c.f.since = c.f.clock;
    const double until = wait > 0.0 ? c.f.since + wait : 1e300;
    if (c.m.pins.seen() < c.f.clock && c.f.clock > c.f.since) return Did::Again;
    if (Touch t; c.m.windows.touched(t))
        return c.f.stage = 0, c.give(c.m.list({c.m.str(t.title), c.m.str(t.slider), Value::of(t.what), Value::of(t.x), Value::of(t.y), Value::of(t.flags)}, Sort::Tuple));
    if (const int key = c.m.windows.key(); key >= 0) return c.f.stage = 0, c.give(Value::of(key));
    if (c.f.clock >= until) return c.f.stage = 0, c.give(Value::of(-1));
    waits(c.m, c.f, std::min(until, c.f.clock + 0.01));
    return Did::Again;
}

const std::vector<Entry> kEntries = {{"found", cFound, 0, 0}, {"stream", cStream, 0, 0}, {"encode", cEncode, 0, 0}, {"decode", cDecode, 0, 0}, {"kind", cKind, 0, 0}, {"turn", cTurn, 0, 0}, {"show", cShow, 0, 0}, {"hide", cHide, 0, 0}, {"shown", cIsShown, 0, 0}, {"open", cOpen, 0, 0}, {"slider", cSlider, 0, 0}, {"key", cKey, 0, 0}};
const struct {
    const char* name;
    NativeFn    fn;
} kMethods[] = {{"start", fStart}, {"stop", fStop}, {"wish", fWish}, {"next", fNext}, {"picture", fPicture}, {"runs", fRuns}, {"pool", fPool}, {"get", fGet}, {"data", fData}, {"back", fBack}};

}  // namespace

const std::vector<Entry>& cameraEntries() { return kEntries; }
NativeFn cameraMethod(const std::string& name) {
    for (const auto& k : kMethods)
        if (name == k.name) return k.fn;
    return nullptr;
}

}  // namespace ckt
