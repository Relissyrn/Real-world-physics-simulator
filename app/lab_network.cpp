// app/lab_network.cpp - the neural networks of the mini-computers as people draw them: a row for each layer, with what comes
// out of it while the program runs, and between the rows the connections that matter at the moment.
#include "lab.hpp"

#include "../circuit/minds.hpp"
#include "../circuit/network_chore.hpp"
#include "../circuit/pictures.hpp"

namespace dpapp {

namespace {

constexpr float kZone = 50.0f, kRoomy = 92.0f, kFirst = 38.0f;  // the room above a layer, for what leads to it and what it is called: at least, at most; above the first ones
constexpr float kApart = 16.0f;                 // between two layers side by side
constexpr float kUnder = 13.0f;                 // a line of words under a number
constexpr float kBest = 15.0f;                  // a line of the list of the strongest
constexpr int   kLines = 260;                   // so many connections are drawn between two layers

std::wstring grouped(double n) {  // 9,427
    std::wstring s = wfmt(L"%.0f", n);
    for (size_t k = s.size(); k > 3 && k <= s.size();) s.insert(k -= 3, L",");
    return s;
}
std::wstring numberText(double x, bool brief = false) {  // brief: there is little room, and nearly nothing is nothing
    const double a = std::fabs(x);
    std::wstring s = a >= 10000.0 ? wfmt(brief ? L"%.0e" : L"%.1e", x) : a > 0.0 && a < 0.001 && !brief ? wfmt(L"%.1e", x) : a >= 100.0 ? wfmt(L"%.0f", x) : a >= 10.0 ? wfmt(L"%.1f", x) : wfmt(L"%.2f", x);
    if (s == L"-0.00") s = L"0.00";
    for (wchar_t& c : s)
        if (c == L'-') c = L'\u2212';
    return s;
}
std::wstring timeText(double s) { return labValue(s, "s", 3, true); }

// Red above nothing, blue below it, the stronger the more: the colours that voltages have.
uint32_t base() { return theme::light ? 0xE9ECF0 : 0x161C24; }
uint32_t shade(double t) {
    static uint32_t table[2][511];
    static bool     made = false;
    if (!made) {
        for (int light = 0; light < 2; ++light)
            for (int k = 0; k < 511; ++k) {
                const double   u = (k - 255) / 255.0, a = std::pow(std::fabs(u), 0.7);
                const uint32_t from = light ? 0xE9ECF0 : 0x161C24, to = u > 0.0 ? (light ? 0xD6302F : 0xF2605F) : light ? 0x1F6FD0 : 0x3F97F6;
                uint32_t       r = 0;
                for (int shift = 0; shift < 24; shift += 8) {
                    const double x = static_cast<double>(from >> shift & 255), y = static_cast<double>(to >> shift & 255);
                    r |= static_cast<uint32_t>(std::lround(x + (y - x) * a)) << shift;
                }
                table[light][k] = r;
            }
        made = true;
    }
    return table[theme::light ? 1 : 0][static_cast<int>(std::lround(255.0 * std::clamp(t == t ? t : 0.0, -1.0, 1.0))) + 255];
}
void paint(ckt::Picture& p, int x, int y, uint32_t c) {
    unsigned char* const to = p.row(y) + 3 * x;
    to[0] = static_cast<unsigned char>(c >> 16), to[1] = static_cast<unsigned char>(c >> 8), to[2] = static_cast<unsigned char>(c);
}

}  // namespace

// ---- A network as it is drawn ----------------------------------------------------------------------------------------------
struct Lab::Net {
    enum class As { Nothing, Cells, Maps, Table, Photo };
    struct Link {
        int   from = 0, to = 0;
        float strength = 0.0f;  // -1 to 1
    };
    struct Block {  // a stage
        // Its numbers: so many tables, of so many rows and columns, and how far each is from the next.
        int       view = 0;
        long long maps = 1, high = 1, wide = 0, mapStep = 0, rowStep = 0, step = 1;
        // Where they stand. y counts from the top of the drawing.
        As    as = As::Nothing;
        Box   at{};
        float zone = 0.0f, left = 0.0f, right = 0.0f;  // where the room above them begins; the column
        int   shown = 0, cols = 1, best = 0;           // so many cells or maps, in rows of so many; so many are listed below them
        float cell = 0.0f, cellH = 0.0f, gap = 0.0f;
        bool  words = false;                           // each has its number beside it
        // What was painted there.
        long long           painted = -1, linked = -1;
        double              top = 0.0, low = 0.0, most = 0.0;  // the scale; of a photo, what is black and what is white
        std::vector<double> x;
        std::vector<int>    first;                     // the strongest
        ckt::Picture        picture;                   // to become a bitmap
        bool                fresh = false;
        Shown               is;
        std::vector<Link>   links;
        std::vector<float>  weights;
        bool                weighed = false;
    };
    std::shared_ptr<ckt::Mind> mind;
    std::vector<Block>         blocks;
    std::vector<ckt::Tensor>   values;       // of the run that is shown
    std::vector<ckt::Layer>    layers;
    std::vector<ckt::Shape>    shapes;       // before the first run: what a trial with nothing but zeros has told
    long long                  run = 0, stamp = 0;
    double                     at = -1.0;    // when it was taken over
    float                      width = 0.0f, high = 0.0f, zone = kZone;
    bool                       light = false;
    std::unique_ptr<ckt::Chore> again;       // the last run once more, since nobody looked when it was made; or that trial
    long long                  againFor = -1;
    double                     rateAt = 0.0, rate = 0.0;  // how often it runs
    long long                  rateRuns = 0;
    int                        part = 0;

    void shapeOf(size_t k);
    void layOut(float w, float room);
    void see(size_t k, float scale);
    void link(size_t k, int one, int source);
    std::vector<double> numbers(size_t k, long long from, long long step_, size_t many) const {
        const Block&           b = blocks[k];
        const ckt::Stage::View& v = mind->stages[k].views[static_cast<size_t>(b.view)];
        const ckt::Tensor&     t = values[static_cast<size_t>(v.at)];
        std::vector<double>    r(many);
        if (many && from >= 0 && step_ >= 0 && static_cast<double>(from) + static_cast<double>(many - 1) * static_cast<double>(step_) < static_cast<double>(t.count())) ckt::numbersAt(*mind->net, v, t, from, step_, many, r.data());
        return r;
    }
    bool seen(size_t k) const {  // there is something to show in it
        const auto& v = mind->stages[k].views;
        return !v.empty() && !values.empty() && values[static_cast<size_t>(v[static_cast<size_t>(blocks[k].view)].at)];
    }
    float xOf(const Block& b, int i) const {  // the middle of a cell, a map, a column
        switch (b.as) {
            case As::Cells:
            case As::Maps: return b.at.left + static_cast<float>(i % b.cols) * (b.cell + b.gap) + 0.5f * b.cell;
            default: return b.at.left + (b.at.right - b.at.left) * (static_cast<float>(i) + 0.5f) / static_cast<float>(std::max(1ll, b.wide));
        }
    }
    Box cellAt(const Block& b, int i) const { return boxOf(b.at.left + static_cast<float>(i % b.cols) * (b.cell + b.gap), b.at.top + static_cast<float>(i / b.cols) * (b.cellH + b.gap), b.cell, b.cellH); }
    void drop() {
        for (Block& b : blocks) safeRelease(b.is.bitmap), b.painted = -1;
    }
    ~Net() { drop(); }
};

// How the numbers of a stage lie in their tensor.
void Lab::Net::shapeOf(size_t k) {
    const ckt::Stage& s = mind->stages[k];
    Block&            b = blocks[k];
    b.maps = b.high = 1, b.wide = 0, b.mapStep = b.rowStep = 0, b.step = 1, b.view = 0;
    const auto shape = [&](size_t v, ckt::Shape& to) {
        const auto t = static_cast<size_t>(s.views[v].at);
        if (!values.empty() && values[t]) to = values[t].shape;
        else if (t < shapes.size() && !shapes[t].empty()) to = shapes[t];
        else if (mind->net->graph.ports[t].known) to = mind->net->graph.ports[t].shape;
        else return false;
        double all = 1.0;
        for (long long& n : to) n = n < 0 ? 1 : n, all *= static_cast<double>(n);
        return all >= 1.0 && all < 1e12;  // (a damaged file may say anything)
    };
    ckt::Shape n;
    // Pictures, if they are any.
    for (size_t v = 0; v < s.views.size(); ++v) {
        const int c = s.views[v].maps;
        if (c < 1 || c > 3 || !shape(v, n) || n.size() != 4) continue;
        const size_t h = c == 1 ? 2 : 1, w = c == 3 ? 2 : 3;
        if (n[h] * n[w] <= 1) break;  // (each picture is a single number)
        const long long each[4] = {n[1] * n[2] * n[3], n[2] * n[3], n[3], 1};
        b.view = static_cast<int>(v), b.maps = n[static_cast<size_t>(c)], b.high = n[h], b.wide = n[w], b.mapStep = each[c], b.rowStep = each[h], b.step = each[w];
        b.as   = s.what == ckt::Stage::Input && (b.maps == 1 || b.maps == 3 || b.maps == 4) && b.high > 3 && b.wide > 3 ? As::Photo : As::Maps;
        return;
    }
    if (s.views.empty() || !shape(0, n)) {
        const bool odd = !s.views.empty() && !values.empty() && values[static_cast<size_t>(s.views[0].at)];  // (none at all, for example)
        b.as = !odd && s.units > 0 && s.what != ckt::Stage::Pictures ? As::Cells : As::Nothing, b.wide = s.units;
        return;
    }
    // A row of numbers, or a table: of the first sample, if there are several.
    int batch = s.views[0].batch;
    if (batch < 0 && n.size() > 1 && n.size() < 4) batch = 0;
    b.wide = 1;
    long long step_ = 1, *const to[3] = {&b.wide, &b.high, &b.maps}, *const steps[3] = {&b.step, &b.rowStep, &b.mapStep};
    for (size_t k_ = n.size(), axis = 0; k_-- > 0 && axis < 3; step_ *= n[k_]) {
        if (n[k_] > 1 && static_cast<int>(k_) != batch) *to[axis] = n[k_], *steps[axis++] = step_;
    }
    b.as = b.maps > 1 ? As::Maps : b.high > 1 ? As::Table : As::Cells;
}

void Lab::Net::layOut(float w, float room_) {
    const std::vector<ckt::Stage>& all = mind->stages;
    blocks.resize(all.size());
    int lines = 0;  // of layers with something above them
    int ranks = 0;
    for (const ckt::Stage& s : all) ranks = std::max(ranks, s.rank + 1);
    std::vector<std::vector<size_t>> rows(static_cast<size_t>(ranks));
    for (size_t k = 0; k < all.size(); ++k) rows[static_cast<size_t>(all[k].rank)].push_back(k);
    float       y    = 0.0f;
    const auto  most = static_cast<size_t>(std::max(1.0f, w / 105.0f));
    const auto  middle = [&](size_t k) {
        float sum = 0.0f;
        for (int f : all[k].from) sum += 0.5f * (blocks[static_cast<size_t>(f)].left + blocks[static_cast<size_t>(f)].right);
        return all[k].from.empty() ? 0.0f : sum / static_cast<float>(all[k].from.size());
    };
    for (std::vector<size_t>& row : rows) {
        std::stable_sort(row.begin(), row.end(), [&](size_t a, size_t b) { return middle(a) < middle(b) - 0.5f; });
        for (size_t from = 0; from < row.size(); from += most) {
            const size_t n    = std::min(most, row.size() - from);
            const float  wide = (w - kApart * static_cast<float>(n - 1)) / static_cast<float>(n), above = all[row[from]].rank ? zone : kFirst;
            lines += all[row[from]].rank ? 1 : 0;
            float        tallest = 0.0f;
            for (size_t i = 0; i < n; ++i) {
                const size_t      k = row[from + i];
                const ckt::Stage& s = all[k];
                Block&            b = blocks[k];
                shapeOf(k);
                b.left = static_cast<float>(i) * (wide + kApart), b.right = b.left + wide, b.zone = y, b.words = false, b.best = 0;
                float         used = 0.0f, tall = 16.0f, down = 0.0f;
                const long long count = b.wide;
                switch (b.as) {
                    case As::Cells: {
                        const bool  ends = s.result || s.what == ckt::Stage::Input;
                        const float room = wide / static_cast<float>(std::max(1ll, count));
                        if (count <= 16 && room >= 33.0f) {  // with their numbers
                            b.cell = b.cellH = 16.0f, b.gap = std::min(60.0f, room) - 16.0f, b.cols = b.shown = static_cast<int>(count), b.words = true;
                            used = static_cast<float>(b.cols) * (b.cell + b.gap) - b.gap + (s.result ? 0.0f : std::min(b.gap, 28.0f)), tall = b.cell;
                            if (ends) down = s.result ? 2.0f * kUnder + 3.0f : 0.0f;
                            break;
                        }
                        float pitch = 0.0f;
                        for (int lots = 1; lots <= 11; ++lots) {  // in as many rows as make them largest
                            const auto  cols_ = static_cast<int>(std::min((count + lots - 1) / lots, 100000ll));
                            const float each = std::min({19.0f, 44.0f / static_cast<float>(lots), wide / static_cast<float>(cols_)});
                            if (each > pitch + 0.01f) pitch = each, b.cols = cols_;
                        }
                        if (pitch < 4.0f) pitch = 4.0f, b.cols = std::max(1, static_cast<int>(wide / pitch));
                        b.gap = pitch >= 11.0f ? 3.0f : pitch >= 6.5f ? 2.0f : 1.0f, b.cell = b.cellH = pitch - b.gap;
                        b.shown = static_cast<int>(std::min(count, static_cast<long long>(b.cols) * std::max(1, static_cast<int>(44.1f / pitch))));
                        used = static_cast<float>(b.cols) * (b.cell + b.gap) - b.gap, tall = static_cast<float>((b.shown + b.cols - 1) / b.cols) * (b.cell + b.gap) - b.gap;
                        if (s.result) b.best = static_cast<int>(std::min(5ll, count)), down = 5.0f + kBest * static_cast<float>(b.best);
                        break;
                    }
                    case As::Maps: {
                        const float shape = static_cast<float>(b.wide) / static_cast<float>(b.high), limit = 9.0f * static_cast<float>(b.high);
                        b.gap = 3.0f, b.cellH = 0.0f;
                        for (int lots = 1; lots <= 5; ++lots) {
                            const auto  cols_ = static_cast<int>(std::min((b.maps + lots - 1) / lots, 100000ll));
                            const float h = std::min({72.0f, limit, 92.0f / static_cast<float>(lots) - b.gap, ((wide + b.gap) / static_cast<float>(cols_) - b.gap) / shape});
                            if (h > b.cellH + 0.01f) b.cellH = h, b.cols = cols_;
                        }
                        if (b.cellH < std::min(15.0f, limit)) b.cellH = std::min(15.0f, limit), b.cols = std::max(1, static_cast<int>((wide + b.gap) / (b.cellH * shape + b.gap)));
                        b.cellH = std::max(b.cellH, 4.0f), b.cell = std::clamp(b.cellH * shape, 4.0f, wide);
                        b.shown = static_cast<int>(std::min(b.maps, static_cast<long long>(b.cols) * std::max(1, static_cast<int>(92.5f / (b.cellH + b.gap)))));
                        used = static_cast<float>(b.cols) * (b.cell + b.gap) - b.gap, tall = static_cast<float>((b.shown + b.cols - 1) / b.cols) * (b.cellH + b.gap) - b.gap;
                        break;
                    }
                    case As::Table: {
                        const float each = std::min({14.0f, wide / static_cast<float>(b.wide), 90.0f / static_cast<float>(b.high)});
                        used = std::min(wide, std::max(each, 3.0f) * static_cast<float>(b.wide)), tall = std::min(90.0f, std::max(each, 3.0f) * static_cast<float>(b.high));
                        break;
                    }
                    case As::Photo: {
                        const float shape = static_cast<float>(b.wide) / static_cast<float>(b.high);
                        tall = std::min({104.0f, wide / shape, 8.0f * static_cast<float>(b.high)}), used = tall * shape;
                        break;
                    }
                    case As::Nothing: used = std::min(wide, 60.0f); break;
                }
                b.at = boxOf(b.left + 0.5f * (wide - used), y + above, used, tall);
                tallest = std::max(tallest, above + tall + down);
            }
            y += tallest + 3.0f;
        }
    }
    high = y;
    if (lines) zone = std::clamp(zone + (room_ - high) / static_cast<float>(lines), kZone, kRoomy);  // (for the next picture)
}

// Works out what a stage shows: colours of numbers, pictures.
void Lab::Net::see(size_t k, float scale) {
    const ckt::Stage& s = mind->stages[k];
    Block&            b = blocks[k];
    if (b.painted == stamp || !seen(k)) return;
    const bool before = b.painted >= 0;
    b.painted = stamp;
    double now = 0.0;
    if (b.as == As::Cells) {
        b.x = numbers(k, 0, b.step, static_cast<size_t>(std::min(b.wide, 1000000ll)));
        for (int i = 0; i < static_cast<int>(b.x.size()); ++i) now = std::max(now, std::fabs(b.x[static_cast<size_t>(i)]));
        b.first.resize(b.x.size());
        for (size_t i = 0; i < b.first.size(); ++i) b.first[i] = static_cast<int>(i);
        std::partial_sort(b.first.begin(), b.first.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(5, b.first.size())), b.first.end(), [&](int i, int j) {
            const double x = b.x[static_cast<size_t>(i)], y = b.x[static_cast<size_t>(j)];
            return x > y || (x == y && i < j);
        });
    }
    const bool bounded = s.curve == "tanh" || s.curve == "sigmoid" || s.curve == "softmax" || s.curve == "clipped";
    const auto settle  = [&](double most) { b.top = bounded && most <= 1.0 ? 1.0 : std::max({most, 0.97 * b.top, 1e-12}); };
    if (b.as == As::Cells) return settle(now);
    if (b.as == As::Nothing) return;
    // A picture of as many dots as the window has there.
    const auto dots  = [&](float v) { return static_cast<int>(std::lround(v * scale)); };
    const Box& r     = b.at;
    const int  W     = std::max(1, dots(r.right) - dots(r.left)), H = std::max(1, dots(r.bottom) - dots(r.top));
    const bool photo = b.as == As::Photo, colour = photo && b.maps >= 3;
    const int  many  = b.as == As::Maps ? b.shown : colour ? 3 : 1;
    // Each table is brought to its size first: the mean of the numbers that fall on a dot, or of some of them.
    const int           w = b.as == As::Maps ? std::max(1, dots(b.cell)) : W, h = b.as == As::Maps ? std::max(1, dots(b.cellH)) : H;
    const auto          high1 = static_cast<int>(b.high), thin = std::max(1, static_cast<int>(b.wide) / (8 * w)), wide1 = static_cast<int>(b.wide) / thin;  // (some of very many)
    std::vector<double> means(static_cast<size_t>(many) * static_cast<size_t>(w) * static_cast<size_t>(h));
    double              least = 1e300, most = -1e300;
    for (int m = 0; m < many; ++m)
        for (int y = 0; y < h; ++y) {
            const int a = static_cast<int>(static_cast<long long>(y) * high1 / h), e = std::max(a + 1, static_cast<int>(static_cast<long long>(y + 1) * high1 / h)), jump = std::max(1, (e - a) / 3);
            double* const to = &means[(static_cast<size_t>(m) * static_cast<size_t>(h) + static_cast<size_t>(y)) * static_cast<size_t>(w)];
            if (y && a == static_cast<int>(static_cast<long long>(y - 1) * high1 / h) && e == a + 1 && h >= high1) {  // (the same row once more)
                std::copy(to - w, to, to);
                continue;
            }
            int rows = 0;
            for (int q = a; q < e; q += jump, ++rows) {
                const std::vector<double> x = numbers(k, m * b.mapStep + q * b.rowStep, b.step * thin, static_cast<size_t>(wide1));
                for (int i = 0; i < w; ++i) {
                    const int c = static_cast<int>(static_cast<long long>(i) * wide1 / w), d = std::max(c + 1, static_cast<int>(static_cast<long long>(i + 1) * wide1 / w)), hop = std::max(1, (d - c) / 4);
                    double    sum = 0.0;
                    int       n   = 0;
                    for (int j = c; j < d; j += hop, ++n) sum += x[static_cast<size_t>(j)];
                    to[i] += sum / n;
                }
            }
            for (int i = 0; i < w; ++i) to[i] /= rows, least = std::min(least, to[i]), most = std::max(most, to[i]);
        }
    settle(std::max(std::fabs(least), std::fabs(most)));
    ckt::Picture p(W, H, 3);
    if (!photo) {
        const uint32_t behind = theme::kPanel;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) paint(p, x, y, behind);
    }
    if (photo) {
        b.low = before ? std::min(least, b.low + 0.03 * (least - b.low)) : least, b.most = before ? std::max(most, b.most + 0.03 * (most - b.most)) : most;
        const double by = 255.0 / std::max(1e-9, b.most - b.low);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                uint32_t c = 0;
                for (int m = 0; m < 3; ++m) c = c << 8 | static_cast<uint32_t>(std::clamp((means[(static_cast<size_t>(colour ? m : 0) * static_cast<size_t>(h) + static_cast<size_t>(y)) * static_cast<size_t>(w) + static_cast<size_t>(x)] - b.low) * by, 0.0, 255.0));
                paint(p, x, y, c);
            }
    } else {
        for (int m = 0; m < many; ++m) {
            const int x0 = b.as == As::Maps ? dots(static_cast<float>(m % b.cols) * (b.cell + b.gap)) : 0, y0 = b.as == As::Maps ? dots(static_cast<float>(m / b.cols) * (b.cellH + b.gap)) : 0;
            for (int y = 0; y < h && y0 + y < H; ++y)
                for (int x = 0; x < w && x0 + x < W; ++x) paint(p, x0 + x, y0 + y, shade(means[(static_cast<size_t>(m) * static_cast<size_t>(h) + static_cast<size_t>(y)) * static_cast<size_t>(w) + static_cast<size_t>(x)] / b.top));
        }
    }
    b.picture = std::move(p), b.fresh = true;
}

// Which connections to a stage matter most: how much each number that comes in pushes each that goes out of a dense one up or down. Without
// a run its weights alone count. one, source: only those to this number, or from that one; -1: all.
void Lab::Net::link(size_t k, int one, int source) {
    const ckt::Stage& s = mind->stages[k];
    Block&            b = blocks[k];
    b.links.clear();
    if (!s.direct || b.as != As::Cells) return;
    const auto   before = static_cast<size_t>(s.from[0]);
    const Block& a      = blocks[before];
    if (s.each) {  // each number leads to the one below it
        for (int i = 0; i < b.shown && i < a.shown && a.as == As::Cells && a.wide == b.wide; ++i)
            if ((one < 0 || i == one) && (source < 0 || i == source)) b.links.push_back({i, i, seen(k) ? static_cast<float>(numbers(k, i, 1, 1)[0] / std::max(1e-12, b.top)) : 0.5f});
        return;
    }
    const auto   out    = static_cast<size_t>(std::max(0ll, s.units));
    if (!b.weighed && s.weights >= 0) {
        const ckt::Tensor& t = mind->net->graph.fixed[static_cast<size_t>(s.weights)];
        if (t.count() <= 2000000) b.weights = ckt::weightsOf(*mind->net, s);
        b.weighed = true;
    }
    if (!out || b.weights.empty() || a.as == As::Nothing) return;
    const size_t in = b.weights.size() / out;
    // Numbers of the same map, or of the same column of a table or a photo, share their lines.
    const bool   maps = a.as == As::Maps, table = a.as == As::Table;
    const double all = static_cast<double>(a.maps) * static_cast<double>(a.high) * static_cast<double>(a.wide);
    if (table ? static_cast<double>(in) != static_cast<double>(a.wide) : static_cast<double>(in) != all) return;
    const size_t sum = static_cast<size_t>(all), groups = a.as == As::Cells || maps ? static_cast<size_t>(a.shown) : static_cast<size_t>(a.wide);
    std::vector<int> group(in);
    for (size_t i = 0; i < in; ++i) group[i] = static_cast<int>(a.as == As::Cells || table ? i : maps ? i / static_cast<size_t>(std::max(1ll, a.mapStep)) % static_cast<size_t>(a.maps) : i / static_cast<size_t>(std::max(1ll, a.step)) % static_cast<size_t>(a.wide));
    const auto                enters = static_cast<size_t>(s.enters);
    const bool                runs   = seen(before) && seen(k) && enters < values.size() && values[enters] && values[enters].count() >= static_cast<long long>(sum);
    std::vector<double>       x(in, 1.0);
    if (runs) {
        ckt::Stage::View v = mind->stages[before].views[0];
        if (v.at != s.enters) v = ckt::Stage::View(), v.at = s.enters;
        ckt::numbersAt(*mind->net, v, values[enters], table ? (a.high - 1) * a.rowStep : 0, table ? a.step : 1, in, x.data());
    }
    const size_t              to   = std::min(out, static_cast<size_t>(b.shown));
    std::vector<float>        force(to * groups), size(runs ? 0 : to * groups);
    for (size_t j = 0; j < to; ++j) {
        if (one >= 0 && j != static_cast<size_t>(one)) continue;
        const float* const w = &b.weights[j * in];
        float* const       f = &force[j * groups];
        for (size_t i = 0; i < in; ++i) {
            const auto g = static_cast<size_t>(group[i]);
            if (g >= groups || (source >= 0 && g != static_cast<size_t>(source))) continue;
            f[g] += w[i] * static_cast<float>(x[i]);
            if (!runs) size[j * groups + g] += std::fabs(w[i]);
        }
    }
    for (size_t i = 0; i < size.size(); ++i) force[i] = force[i] < 0.0f ? -size[i] : size[i];
    std::vector<int> order(force.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
    const size_t most = std::min<size_t>(order.size(), one >= 0 || source >= 0 ? 60 : static_cast<size_t>(std::clamp((b.right - b.left) / width * static_cast<float>(kLines), 70.0f, static_cast<float>(kLines))));
    if (!most) return;
    const auto stronger = [&](int i, int j) { return std::fabs(force[static_cast<size_t>(i)]) > std::fabs(force[static_cast<size_t>(j)]); };
    std::nth_element(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(most - 1), order.end(), stronger);
    order.resize(most);
    std::sort(order.begin(), order.end(), stronger);
    const float top = std::fabs(force[static_cast<size_t>(order[0])]);
    for (size_t i = order.size(); i-- > 0;) {  // (the strongest ones last: they lie on top)
        const auto  at_ = static_cast<size_t>(order[i]);
        const float f   = top > 0.0f ? force[at_] / top : 0.0f;
        if (std::fabs(f) > 0.03f) b.links.push_back({static_cast<int>(at_ % groups), static_cast<int>(at_ / groups), f});
    }
}

void Lab::dropNetworks() {
    if (net_) net_->drop();
}
void Lab::leaveNetwork(ckt::Mind& m) { m.watched = false; }

// ---- Which one is shown ----------------------------------------------------------------------------------------------------
// The networks of a computer: those that its program has loaded, and those that only lie beside it.
Lab::Minds Lab::networksOf(const ckt::Part& p, int live) {
    Minds all;
    if (const ckt::Computer* c = live >= 0 ? static_cast<const ckt::Live&>(live_).computer(live) : nullptr) all = c->program().minds();
    const size_t loaded = all.size();
    for (const auto& [name, bytes] : p.files.all()) {
        if (!isNetwork(name)) continue;
        const size_t      slash = name.rfind('/');
        const std::string own   = slash == std::string::npos ? name : name.substr(slash + 1);
        if (std::any_of(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(loaded), [&](const auto& m) { return m->name == own; })) continue;
        if (const auto m = networkIn(p, name, bytes)) all.push_back(m);
    }
    return all;
}

bool Lab::isNetwork(const std::string& name) {
    const auto ends = [&name](const char* e) { return name.size() > std::strlen(e) && _stricmp(name.c_str() + name.size() - std::strlen(e), e) == 0; };
    return ends(".onnx") || ends(".tflite");
}

// One that lies in a file: it is read once. Null: the lab cannot read it.
std::shared_ptr<ckt::Mind> Lab::networkIn(const ckt::Part& p, const std::string& name, const std::shared_ptr<const std::string>& bytes) {
    const auto known = networks_.find(bytes);
    if (known != networks_.end()) return known->second.first;
    if (networks_.size() > 40) networks_.clear();
    std::shared_ptr<ckt::Mind> m;
    std::string                why;
    try {
        const size_t      slash  = name.rfind('/');
        const std::string folder = slash == std::string::npos ? "" : name.substr(0, slash + 1);
        const auto        net    = ckt::Network::read(*bytes, [&](const std::string& other, std::string& to) {
            const std::string* const f = p.files.find(folder + other);
            return f && (to = *f, true);
        });
        m       = std::make_shared<ckt::Mind>();
        m->name = name.substr(folder.size()), m->net = net;
    } catch (const ckt::NetworkFault& f) {
        m.reset(), why = f.text.empty() ? "it is damaged" : f.text;
    } catch (const std::exception& e) {
        m.reset(), why = e.what();
    }
    networks_[bytes] = {m, fromUtf8(why)};
    return m;
}

// ---- The panel -------------------------------------------------------------------------------------------------------------
bool Lab::drawNetworkFile(const Box& r, const ckt::Part& p, int live) {
    const auto at = p.files.all().find(codeFile_);
    if (at == p.files.all().end() || !isNetwork(codeFile_)) return false;
    std::shared_ptr<ckt::Mind> m = networkIn(p, codeFile_, at->second);
    if (!m) return false;
    for (const auto& k : networksOf(p, live))  // (if the program has loaded it, it is that one)
        if (k->name == m->name && k->net->bytes == m->net->bytes) m = k;
    if (netFile_ != codeFile_) netFile_ = codeFile_, netScroll_ = 0.0f;
    round(r, 5.0f, hex(theme::kPanel));
    edge(r, 5.0f, hex(theme::kLine));
    Hot& h   = hot(r, {wNet, -2, 0}, nullptr);
    h.cursor = IDC_ARROW;
    h.wheel  = [this](double notches, bool) { netScroll_ = std::clamp(netScroll_ - 60.0f * static_cast<float>(notches), 0.0f, netMost_); };
    const Box in = {r.left + 1.0f, r.top + 2.0f, r.right - 1.0f, r.bottom - 2.0f};
    clip(in);
    const float top = r.top + 10.0f;
    float       y   = top - netScroll_;
    drawNetwork(m, p, in, r.left + 12.0f, r.right - r.left - 26.0f, y, netScroll_);
    unclip();
    netMost_   = std::max(0.0f, y + netScroll_ + 10.0f - r.bottom);
    netScroll_ = std::clamp(netScroll_, 0.0f, netMost_);
    if (netMost_ > 0.0f) {
        const float full = in.bottom - in.top - 4.0f, part = full * full / (full + netMost_);
        round(boxOf(r.right - 5.5f, in.top + 2.0f + (full - part) * netScroll_ / netMost_, 3.0f, part), 1.5f, hex(theme::kInk, 0.18f));
    }
    return true;
}

void Lab::drawNetworks(const ckt::Part& p, int live, const Box& r, float& y) {
    const Minds all = networksOf(p, live);
    if (all.empty()) {
        y = paragraph(L"Its program has loaded no neural network.", sideX_, y, sideW_, kFontSmall, hex(theme::kMuted));
        return;
    }
    size_t which = 0;
    while (which + 1 < all.size() && all[which]->name != netName_) ++which;
    if (all[which]->name != netName_) which = 0;
    if (all.size() > 1) {
        float x = sideX_;
        for (size_t k = 0; k < all.size(); ++k) {
            const std::wstring name = all[k]->name.empty() ? wfmt(L"Network %d", static_cast<int>(k) + 1) : cut(fromUtf8(all[k]->name), 150.0f, kFontSmall);
            const float        w    = widthOf(name, kFontSmall) + 18.0f;
            if (x > sideX_ && x + w > sideX_ + sideW_) x = sideX_, y += 27.0f;
            chip(x, y, {wNet, -1, static_cast<int>(k)}, name, k == which, [this, own = all[k]->name] { netName_ = own, sideScroll_ = 0.0f; }, all[k]->runs ? L"" : L"It has not been run yet.");
            x += w + 5.0f;
        }
        y += 32.0f;
    }
    drawNetwork(all[which], p, r, sideX_, sideW_, y, sideScroll_);
}

void Lab::drawNetwork(const std::shared_ptr<ckt::Mind>& mind, const ckt::Part& p, const Box& r, float x, float w, float& y, float scrolled) {
    if (!net_ || net_->mind != mind) net_ = std::make_shared<Net>(), net_->mind = mind, net_->part = p.id;
    Net&             n    = *net_;
    const ckt::Mind& m    = *mind;
    const float      s    = a_.dpi_ / 96.0f;
    const double     time = live_.time();
    mind->look();
    netSeen_ = mind;
    // What the latest run has brought, some twenty times a second, and not before the board has it.
    const bool still = m.runs == 0;
    if (!still && m.runs != n.run && !m.values.empty() && m.at <= time + 1e-9 && (now_ > n.at + 0.045 || n.values.empty())) {
        n.values = m.values, n.layers = m.layers, n.run = m.runs, n.at = now_, ++n.stamp;
        n.again.reset();
    }
    const bool worth = still || !m.apart || (!m.in.empty() && now_ > n.at + 0.045);
    if (worth && (n.values.empty() || m.apart) && m.values.empty() && !n.again && n.againFor != m.runs && std::none_of(m.net->graph.ports.begin(), m.net->graph.ports.end(), [](const ckt::Port& k) { return k.variable || k.words; })) {
        ckt::Run again;  // nobody looked when it ran, or it is computed elsewhere: the same once more, with an eye on it
        bool     sound = true;
        for (const auto& [at, t] : m.in) again.in.emplace_back(at, ckt::copyOf(t));
        for (size_t k = 0; still && k < m.net->graph.in.size(); ++k) {
            const ckt::Port& in = m.net->graph.ports[static_cast<size_t>(m.net->graph.in[k])];
            ckt::Shape       to = in.shape;
            for (long long& d : to) d = std::max(1ll, d);
            try {
                again.in.emplace_back(m.net->graph.in[k], ckt::Tensor(in.kind, to));
            } catch (const ckt::NetworkFault&) {
                sound = false;  // (it says that its input is larger than any memory)
            }
        }
        again.keeps = true, again.only = m.shown, n.againFor = m.runs;
        if (sound) n.again = std::make_unique<ckt::Chore>(m.net, std::move(again), ckt::Network::Memory());
    }
    if (n.again && n.again->done(0.0)) {
        if (!n.again->fault.code && n.againFor == 0) {
            for (const ckt::Tensor& t : n.again->run.values) n.shapes.push_back(t.shape);
        } else if (!n.again->fault.code && (n.values.empty() || m.apart)) n.values = std::move(n.again->run.values), n.layers = std::move(n.again->run.layers), n.run = n.againFor, n.at = now_, ++n.stamp;
        n.again.reset();
    }
    if (n.light != theme::light || n.width != w) n.light = theme::light, n.width = w, ++n.stamp;
    if (m.at < n.rateAt || m.runs < n.rateRuns) n.rateAt = m.at, n.rateRuns = m.runs, n.rate = 0.0;
    if (m.at - n.rateAt >= 1.0) n.rate = n.rateRuns ? static_cast<double>(m.runs - n.rateRuns) / (m.at - n.rateAt) : 0.0, n.rateAt = m.at, n.rateRuns = m.runs;
    if (time - m.at > 3.0) n.rate = 0.0;

    // What it is, and how long the board needs for it.
    const std::string& own  = m.net->graph.name;  // (what the libraries write if nobody has given it a name says nothing)
    const std::wstring name = !m.name.empty() ? fromUtf8(m.name) : own.empty() || own.size() > 40 || own == "main" || own.compare(0, 5, "main_") == 0 || own.compare(0, 5, "torch") == 0 ? L"The network in its program" : fromUtf8(own);
    write(cut(name, w - 70.0f, kFontKey), boxOf(x, y, w, 19.0f), kFontKey, hex(theme::kText));
    write(labValue(static_cast<double>(m.net->bytes), "B", 3, true), boxOf(x, y, w, 19.0f), kFontSmallRight, hex(theme::kMuted));
    y += 20.0f;
    size_t learned = 0;
    for (const ckt::Stage& k : m.stages) learned += k.learned > 0.0 && k.what != ckt::Stage::Input && !k.each ? 1 : 0;
    std::wstring about = grouped(m.net->weights()) + (learned ? wfmt(L" weights in %d layer%ls.", static_cast<int>(learned), learned == 1 ? L"" : L"s") : L" weights.");
    if (still) about += L" It has not been run yet: this is how it is built.";
    else {
        about += L" A run takes " + timeText(m.takes) + L" on this board" + (n.rate >= 1.5 ? wfmt(L", %.0f times a second.", n.rate) : wfmt(L"; %ls so far.", (grouped(static_cast<double>(m.runs)) + (m.runs == 1 ? L" run" : L" runs")).c_str()));
        if (n.values.empty()) about += n.again ? L" Looking at it\u2026" : L" What comes out of its layers is shown from the next run on.";
    }
    y = paragraph(about, x, y, w, kFontSmall, hex(theme::kMuted), 15.5f) + 7.0f;

    n.layOut(w, r.bottom - y - scrolled - 72.0f);
    const float   top = std::round(y * s) / s;  // (on whole pixels: the pictures are as fine as they are)
    const Colour  plus = hex(theme::light ? 0xD6302F : 0xF2605F), minus = hex(theme::light ? 0x1F6FD0 : 0x3F97F6);
    const auto    moved = [&](const Box& b) { return Box{x + b.left, top + b.top, x + b.right, top + b.bottom}; };
    const auto    inSight = [&](float a, float b) { return top + b > r.top && top + a < r.bottom; };
    double        all = 0.0;
    for (const ckt::Layer& l : n.layers) all += m.pace.time(l.work, 1);
    const Id under = hover_.what == wNet && !held() ? hover_ : Id{0, -1, -1};
    for (size_t k = 0; k < m.stages.size(); ++k) {
        const ckt::Stage& q = m.stages[k];
        Net::Block&       b = n.blocks[k];
        // Ways that lead past other layers, along the edge.
        for (int f : q.from) {
            const Net::Block& a = n.blocks[static_cast<size_t>(f)];
            if (m.stages[static_cast<size_t>(f)].rank + 1 == q.rank || !inSight(a.at.top, b.at.top)) continue;
            const bool   leftSide = a.left + a.right <= w + 1.0f;
            const float  lane = leftSide ? x - 4.0f - 2.5f * static_cast<float>(f % 3) : x + w + 4.0f + 2.5f * static_cast<float>(f % 3);
            const Box    from = moved(a.at), to = moved(b.at);
            const float  y0 = 0.5f * (from.top + from.bottom), y1 = to.top + std::min(8.0f, 0.5f * (to.bottom - to.top));
            const Colour c = hex(theme::kInk, 0.2f);
            stroke(leftSide ? from.left - 2.0f : from.right + 2.0f, y0, lane, y0, c), stroke(lane, y0, lane, y1, c), stroke(lane, y1, leftSide ? to.left - 2.0f : to.right + 2.0f, y1, c);
        }
        if (!inSight(b.zone, b.at.bottom + 2.0f * kUnder + 5.0f * kBest)) continue;
        n.see(k, s);
        const Box box = moved(b.at);
        // What leads to it: the connections that matter most, or only that there is a way.
        const int stage = static_cast<int>(k), one = under.a == stage ? under.b : -1, source = q.direct && under.a == q.from[0] ? under.b : -1;
        const long long key = 4096ll * 4096ll * n.stamp + 4096ll * (one + 1) + source + 1;
        if (b.linked != key) n.link(k, one, source), b.linked = key;
        const bool only = one >= 0 || source >= 0;
        for (int f : q.from) {
            const Net::Block& a = n.blocks[static_cast<size_t>(f)];
            if (!b.links.empty() || m.stages[static_cast<size_t>(f)].rank + 1 != q.rank) continue;
            const Box   from = moved(a.at);
            const Point way[4] = {{from.left, from.bottom + 2.0f}, {from.right, from.bottom + 2.0f}, {box.right, box.top - 2.0f}, {box.left, box.top - 2.0f}};
            a_.polygon(way, 4, hex(theme::kInk, 0.045f), hex(theme::kInk, 0.0f), 0.5f);
        }
        if (!b.links.empty()) {
            const Net::Block& a  = n.blocks[static_cast<size_t>(q.from[0])];
            const float       y0 = top + a.at.bottom + 1.0f, y1 = box.top - 1.0f;
            for (const Net::Link& l : b.links) {
                Colour      c = l.strength > 0.0f ? plus : minus;
                const float f = std::fabs(l.strength);
                c.a = (only ? 0.35f : still ? 0.08f : 0.10f) + (only ? 0.6f : still ? 0.35f : 0.65f) * f * f;
                stroke(x + n.xOf(a, l.from), y0, x + n.xOf(b, l.to), y1, c, 0.8f + 1.2f * f);
            }
        }
        // Its name lies over them.
        const float  room = b.right - b.left;
        std::wstring title = fromUtf8(q.what == ckt::Stage::Input ? "Input \xC2\xB7 " + q.name : q.name), facts;
        if (!q.curve.empty() && q.what != ckt::Stage::Input) title += L" \u00B7 " + fromUtf8(q.curve);
        const std::wstring many = b.as == Net::As::Maps ? grouped(static_cast<double>(b.maps)) + wfmt(L" map%ls of %lld\u00D7%lld", b.maps == 1 ? L"" : L"s", b.high, b.wide)
                                : b.as == Net::As::Photo ? wfmt(L"%lld\u00D7%lld%ls", b.high, b.wide, b.maps == 3 ? L", in colour" : L"")
                                : b.as == Net::As::Table ? wfmt(L"%lld\u00D7%lld numbers", b.high, b.wide)
                                : b.as == Net::As::Cells ? grouped(static_cast<double>(b.wide)) + (q.what == ckt::Stage::Dense && !q.result ? L" neuron" : L" number") + (b.wide == 1 ? L"" : L"s") : L"";
        double takes = 0.0;
        for (int i : q.nodes)
            if (static_cast<size_t>(i) < n.layers.size()) takes += m.pace.time(n.layers[static_cast<size_t>(i)].work, 1);
        takes = all > 0.0 ? m.takes * takes / all : 0.0;
        facts = many;
        if (q.learned > 0.0) facts += (facts.empty() ? L"" : L" \u00B7 ") + grouped(q.learned) + L" weights";
        if (takes > 0.0 && q.what != ckt::Stage::Input) facts += L" \u00B7 " + timeText(takes);
        title = cut(title, room - 8.0f, kFontKey), facts = cut(facts, room - 8.0f, kFontSmall);
        const float wide = std::max(widthOf(title, kFontKey), widthOf(facts, kFontSmall)) + 10.0f, y0 = top + b.zone + (q.rank ? 0.5f * (b.at.top - b.zone - 33.0f) - 1.0f : 0.0f);
        const Box   label = boxOf(x + b.left, y0, wide, 33.0f);
        if (q.rank) round(label, 4.0f, hex(theme::kPanel, 0.84f));
        write(title, boxOf(label.left + (q.rank ? 5.0f : 0.0f), y0 + 1.0f, room, 17.0f), kFontKey, hex(theme::kText));
        write(facts, boxOf(label.left + (q.rank ? 5.0f : 0.0f), y0 + 16.5f, room, 15.0f), kFontSmall, hex(theme::kMuted));
        {
            Hot& h   = hot(label, {wNet, stage, -1}, nullptr);
            h.cursor = IDC_ARROW, h.title = fromUtf8(q.what == ckt::Stage::Input ? "Input" : q.name);
            std::wstring parts;
            for (size_t i = 0; i < q.nodes.size() && i < 8; ++i) parts += (i ? L", " : L"") + fromUtf8(m.net->graph.nodes[static_cast<size_t>(q.nodes[i])].op);
            if (q.nodes.size() > 8) parts += L"\u2026";
            h.tip = (many.empty() ? L"" : many + L". ") + (q.learned > 0.0 ? grouped(q.learned) + L" weights. " : std::wstring()) + (takes > 0.0 ? timeText(takes) + wfmt(L" of the board\u2019s time, %.0f\u00A0%% of a run. ", 100.0 * takes / m.takes) : std::wstring())
                  + (parts.empty() ? std::wstring() : L"In the file: " + parts + L".");
        }
        // Its numbers.
        const bool runs = n.seen(k);
        const float mx = a_.mouseX_, my = a_.mouseY_;
        int pointed = -1;
        if (b.as == Net::As::Cells || b.as == Net::As::Maps) {
            const int col = static_cast<int>(std::floor((mx - box.left + 0.5f * b.gap) / (b.cell + b.gap))), row = static_cast<int>(std::floor((my - box.top + 0.5f * b.gap) / (b.cellH + b.gap)));
            if (col >= 0 && col < b.cols && row >= 0 && row * b.cols + col < b.shown) pointed = row * b.cols + col;
        }
        if (b.as == Net::As::Cells) {
            const bool discs = b.cell >= 5.0f;
            for (int i = 0; i < b.shown; ++i) {
                Box       c = moved(n.cellAt(b, i));
                const bool on = under.a == stage && under.b == i;
                if (runs) {
                    const double v = b.x[static_cast<size_t>(i)];
                    round(c, discs ? 0.5f * b.cell : 0.0f, hex(shade(v / b.top)));
                } else round(c, discs ? 0.5f * b.cell : 0.0f, hex(base()));
                if (b.cell >= 7.0f) edge(c, 0.5f * b.cell, hex(theme::kInk, runs ? 0.14f : 0.3f), 0.8f);
                if (on) edge({c.left - 1.5f, c.top - 1.5f, c.right + 1.5f, c.bottom + 1.5f}, 0.5f * b.cell + 1.5f, hex(theme::kText), 1.4f);
            }
            if (b.words && runs) {
                const bool shares = q.curve == "softmax";
                for (int i = 0; i < b.shown; ++i) {
                    const Box    c = moved(n.cellAt(b, i));
                    const float  mid = 0.5f * (c.left + c.right), half = 0.5f * (b.cell + b.gap);
                    const double v = b.x[static_cast<size_t>(i)];
                    const auto&  t = steady({wNet, 100000 + stage, i}, [&] { return shares ? wfmt(L"%.0f %%", 100.0 * v) : numberText(v, true); });
                    const bool   best = q.result && b.shown > 1 && b.first[0] == i && shares;
                    if (q.result) {
                        if (b.shown > 2 || shares) write(std::to_wstring(i), {mid - half, c.bottom + 1.0f, mid + half, c.bottom + 1.0f + kUnder + 2.0f}, best ? kFontBadge : kFontSmallCenter, hex(best ? theme::kText : theme::kMuted));
                        write(t, {mid - half, c.bottom + (b.shown > 2 || shares ? 1.0f + kUnder : 2.0f), mid + half, c.bottom + 3.0f + 2.0f * kUnder}, best ? kFontBadge : kFontSmallCenter, hex(best ? theme::kText : theme::kMuted));
                    } else write(t, {c.right + 3.0f, c.top - 1.0f, c.right + b.gap, c.bottom + 1.0f}, kFontPin, hex(theme::kMuted));
                }
            }
            for (int i = 0; i < b.best && runs; ++i) {
                const int    at = b.first[static_cast<size_t>(i)];
                const double v = b.x[static_cast<size_t>(at)];
                const float  ly = box.bottom + 5.0f + kBest * static_cast<float>(i), from = x + b.left + 46.0f, to = x + b.right - 52.0f;
                write(std::to_wstring(at), {x + b.left, ly, from - 8.0f, ly + kBest}, kFontSmallRight, hex(theme::kText));
                round({from, ly + 3.5f, std::max(from + 1.0f, from + (to - from) * static_cast<float>(std::clamp(v / b.top, 0.0, 1.0))), ly + kBest - 3.5f}, 2.0f, hex(shade(v / b.top)));
                write(q.curve == "softmax" ? wfmt(L"%.0f %%", 100.0 * v) : numberText(v), {to + 6.0f, ly, x + b.right, ly + kBest}, kFontSmall, hex(theme::kMuted));
            }
            Hot& h   = hot({box.left - 1.0f, box.top - 1.0f, box.right + 1.0f, box.bottom + 1.0f}, {wNet, stage, pointed < 0 ? -2 : pointed}, nullptr);  // (-1 is the caption)
            h.cursor = IDC_ARROW;
            if (pointed >= 0) {
                h.title = q.result ? wfmt(L"Number %d", pointed) : (q.what == ckt::Stage::Dense ? L"Neuron " : L"Number ") + wfmt(L"%d of %lld", pointed + 1, b.wide);
                h.tip = (runs ? numberText(b.x[static_cast<size_t>(pointed)]) + L". " : std::wstring()) + (q.direct && !b.links.empty() ? std::wstring(runs ? L"The lines lead to it: a red one pushes it up now, a blue one down." : L"Its strongest connections: red ones with a positive weight, blue ones with a negative.") : std::wstring());
            }
        } else if (b.as == Net::As::Nothing) {
            round(box, 4.0f, hex(base()));
            write(L"?", box, kFontSmallCenter, hex(theme::kMuted));
        } else {
            if (runs && b.fresh) keepPicture(b.is, b.picture), b.fresh = false;
            if (runs && b.is.bitmap) {
                const float left = std::round(box.left * s) / s, high = std::round(box.top * s) / s;
                a_.image(b.is.bitmap, {left, high, left + static_cast<float>(b.picture.w) / s, high + static_cast<float>(b.picture.h) / s}, b.is.version, 1.0f);
                if (b.as != Net::As::Maps) edge(box, 0.0f, hex(theme::kInk, 0.14f), 0.8f);
            } else if (b.as == Net::As::Maps) {
                for (int i = 0; i < b.shown; ++i) fill(moved(n.cellAt(b, i)), hex(base()));
            } else fill(box, hex(base()));
            if (b.as == Net::As::Maps && pointed >= 0 && under.a == stage && under.b == pointed) {
                const Box c = moved(n.cellAt(b, pointed));
                edge({c.left - 1.0f, c.top - 1.0f, c.right + 1.0f, c.bottom + 1.0f}, 0.0f, hex(theme::kText), 1.2f);
            }
            Hot& h   = hot(box, {wNet, stage, pointed < 0 ? -2 : pointed}, nullptr);
            h.cursor = IDC_ARROW;
            if (b.as == Net::As::Maps && pointed >= 0) {
                h.title = wfmt(L"Map %d of %lld", pointed + 1, b.maps);
                if (runs && b.high * b.wide < 4000000) {
                    double least = 1e300, most = -1e300;
                    for (long long i = 0; i < b.high; ++i)
                        for (double v : n.numbers(k, pointed * b.mapStep + i * b.rowStep, b.step, static_cast<size_t>(b.wide))) least = std::min(least, v), most = std::max(most, v);
                    h.tip = L"Its numbers lie between " + numberText(least) + L" and " + numberText(most) + L".";
                }
            }
        }
        const long long others = b.as == Net::As::Cells ? b.wide - b.shown : b.as == Net::As::Maps ? b.maps - b.shown : 0;
        if (others > 0) write(L"+ " + grouped(static_cast<double>(others)) + L" more", {x + b.left, box.top - 15.0f, x + b.right, box.top - 1.0f}, kFontSmallRight, hex(theme::kFaint));
    }
    y = top + n.high + 8.0f;
    y = paragraph(still ? L"Lines: the strongest connections of each layer, red ones with a positive weight, blue ones with a negative." :
                          L"Red numbers are positive, blue ones negative, the stronger the further from zero. Lines are the connections that matter most now: a red one pushes the number it leads to up, a blue one down. Point at a number to see its own.", x, y, w, kFontSmall, hex(theme::kFaint), 15.5f);
}

}  // namespace dpapp
