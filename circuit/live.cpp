// =============================================================================
//  circuit/live.cpp  -  a sheet that is switched on (see live.hpp)
// =============================================================================
#include "live.hpp"
#include "camera.hpp"
#include "cards.hpp"
#include "curves.hpp"
#include "devices.hpp"
#include "modules.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <typeinfo>

namespace ckt {

namespace {

constexpr double kStep  = 0.00254;   // m: one step of the grid
constexpr double kCable = 0.00064;   // m: how thick the wires of the sheet are
constexpr size_t kBins  = 1 << 14;
constexpr int    kPerWindow = 4096;  // bins in what the scope shows

// Moments that repeat every so many of them: the smallest such number that accounts for the latest ones as far back as any
// does, or 0. first: where that begins. Two pulses close together, and so on over and over, are a pattern of two.
int pattern(const double* at, size_t n, size_t& first) {
    int    best    = 0;
    double reached = 0.0;
    for (size_t m = 1; m <= 6 && m + 1 < n; ++m) {
        const double period = at[n - 1] - at[n - 1 - m];
        size_t       i      = n - 1;  // (from here on the distances are right)
        while (i > m && std::fabs(at[i - 1] - at[i - 1 - m] - period) <= 0.03 * period) --i;
        const size_t alike = n - 1 - i, from = i - m;
        const double reach = at[n - 1] - at[from];
        // Once more is enough where that is all there is; where there is more, as many times as it has parts, and either
        // four times over or most of the way.
        const bool sure = from == 0 ? alike >= 1 : alike >= m && (alike >= 4 * m || reach > 0.5 * (at[n - 1] - at[0]));
        if (sure && reach > 1.25 * reached) best = static_cast<int>(m), reached = reach, first = from;
    }
    return best;
}

// Whether there is a wave: a swing that is worth the name beside the voltage it rides on.
bool swings(double low, double high) { return high - low > 5e-3 * std::max(std::fabs(low), std::fabs(high)); }

// A number between -1 and 1 that belongs to this part and this throw of the dice; most are near 0.
double chance(int dice, int id, int which) {
    unsigned long long h = 1469598103934665603ULL;
    double             sum = 0.0;
    for (int v : {dice, id, which}) h = (h ^ static_cast<unsigned>(v)) * 1099511628211ULL;
    for (int i = 0; i < 3; ++i) {
        h ^= h >> 29, h *= 0xbf58476d1ce4e5b9ULL, h ^= h >> 32;
        sum += static_cast<double>(h >> 11) / 9007199254740992.0;
    }
    return std::clamp((sum - 1.5) / 1.5, -1.0, 1.0);
}

}  // namespace

// (Gates have no pins for their supply: what they give comes from it.)
bool givesEnergy(Is is) {
    switch (is) {
        case Is::Battery: case Is::Supply: case Is::Sine: case Is::Generator: case Is::CurrentSource: case Is::Solar: case Is::VoltageGain: case Is::CurrentGain:
        case Is::Not: case Is::And: case Is::Or: case Is::Nand: case Is::Nor: case Is::Xor: case Is::Schmitt: case Is::FlipFlop: return true;
        default: return isBoard(is);
    }
}

// ---- The record --------------------------------------------------------------------------------------------------
void Record::clear() {
    if (bins_.empty()) bins_.resize(kBins);
    head_ = count_ = 0;
    fresh_ = true;
    std::fill(counters_, counters_ + kMost, Counter{});
}
// A rise counts once the trace has come from well below its middle to well above it. The middle is that of the extremes
// of the last window or so.
void Record::count(Bin& b, int i, double t, double v, double span, bool jump) {
    Counter& c = counters_[i];
    if (!std::isfinite(v) || !std::isfinite(v_[i])) {
        c = Counter{};
        return;
    }
    c.low = std::min(c.low, v), c.high = std::max(c.high, v);
    const double low = std::min(c.low, c.lowWas), high = std::max(c.high, c.highWas), middle = 0.5 * (low + high), band = 0.15 * (high - low);
    if (swings(low, high)) {
        if (v < middle - band) c.below = true, c.at = -1.0;
        if (c.below && v_[i] < middle && v >= middle) c.at = jump ? t_ : t_ + (middle - v_[i]) / (v - v_[i]) * (t - t_);
        if (c.below && v > middle + band) {
            constexpr int kLatest = static_cast<int>(sizeof c.latest / sizeof c.latest[0]);
            const double  when    = c.at >= 0.0 ? c.at : t;
            const float   at      = static_cast<float>(when - b.t0);
            if (b.rises[i]++ == 0) b.rise[i] = at;
            b.again[i] = at, c.below = false;
            if (c.rises == kLatest) std::copy(c.latest + 1, c.latest + kLatest, c.latest), --c.rises;
            c.latest[c.rises++] = when;
            size_t first = 0;
            b.every[i]   = static_cast<unsigned char>(pattern(c.latest, static_cast<size_t>(c.rises), first));
        }
    }
    if (t - c.since > span) c.lowWas = c.low, c.highWas = c.high, c.low = kNever, c.high = -kNever, c.since = t;
}
void Record::add(double t, const double* v, double width, bool jump) {
    if (bins_.empty()) bins_.resize(kBins);
    if (fresh_ || !(t > t_)) {
        fresh_ = false;
        t_     = t;
        std::copy(v, v + kMost, v_);
        return;
    }
    Bin* b = count_ ? &bins_[(head_ + count_ - 1) % bins_.size()] : nullptr;
    if (!b || b->t1 != t_ || t - b->t0 > width) {
        if (count_ == bins_.size()) head_ = (head_ + 1) % bins_.size();
        else ++count_;
        b     = &bins_[(head_ + count_ - 1) % bins_.size()];
        b->t0 = t_;
        for (int i = 0; i < kMost; ++i) {
            b->first[i] = b->low[i] = b->high[i] = static_cast<float>(v_[i]);
            b->area[i] = b->square[i] = 0.0;
            b->rises[i] = 0, b->rise[i] = b->again[i] = 0.0f, b->every[i] = 0;
        }
    }
    const double dt = t - t_;
    b->t1 = t;
    for (int i = 0; i < kMost; ++i) {
        const float f = static_cast<float>(v[i]);
        b->last[i]    = f;
        if (f < b->low[i]) b->low[i] = f;
        if (f > b->high[i]) b->high[i] = f;
        b->area[i] += 0.5 * (v_[i] + v[i]) * dt;
        b->square[i] += (v_[i] * v_[i] + v_[i] * v[i] + v[i] * v[i]) / 3.0 * dt;
        count(*b, i, t, v[i], 2000.0 * width, jump);
        v_[i] = v[i];
    }
    t_ = t;
}
size_t Record::find(double t) const {
    size_t a = 0, b = count_;
    while (a < b) {
        const size_t m = (a + b) / 2;
        if ((*this)[m].t1 > t) b = m;
        else a = m + 1;
    }
    return a;
}
bool Record::at(int trace, double t, double& v) const {
    const size_t i = find(t);
    if (i >= count_) {
        if (!count_ || t > to() + 1e-9 * std::fabs(t)) return false;
        v = (*this)[count_ - 1].last[trace];
        return std::isfinite(v);
    }
    const Bin& b = (*this)[i];
    if (t < b.t0) return false;
    const double s = b.t1 > b.t0 ? (t - b.t0) / (b.t1 - b.t0) : 1.0;
    v = b.first[trace] + s * (b.last[trace] - b.first[trace]);
    return std::isfinite(v);
}
Record::Figures Record::figures(int trace, double t0, double t1, bool period) const {
    Figures f;
    double  time = 0.0, area = 0.0, square = 0.0;
    for (size_t i = find(t0); i < count_ && (*this)[i].t0 < t1; ++i) {
        const Bin& b = (*this)[i];
        if (!std::isfinite(b.low[trace]) || !std::isfinite(b.high[trace])) continue;
        // (of a bin that begins before or ends after the stretch, its share)
        const double whole = b.t1 - b.t0, part = std::min(b.t1, t1) - std::max(b.t0, t0), share = whole > 0.0 ? part / whole : 0.0;
        time += part, area += share * b.area[trace], square += share * b.square[trace];
        f.low  = f.any ? std::min<double>(f.low, b.low[trace]) : b.low[trace];
        f.high = f.any ? std::max<double>(f.high, b.high[trace]) : b.high[trace];
        f.any  = true;
    }
    if (!f.any || time <= 0.0) return Figures{};
    f.mean = area / time;
    f.rms  = std::sqrt(std::max(0.0, square / time));
    if (period) f.hertz = rises(trace, t0, t1, f.low, f.high).hertz;
    return f;
}
// When it rises through its middle: as the bins show it, if they are fine enough. If not, as it was counted.
Record::Rises Record::rises(int trace, double t0, double t1, double low, double high) const {
    Rises r;
    if (!swings(low, high)) return r;
    const double middle = 0.5 * (low + high), band = 0.15 * (high - low);
    const size_t from = find(t0);
    const double now  = std::min(t1, to());
    auto         old  = [&](double last) { return now - last > std::max((t1 - t0) / 3.0, 1.5 * r.every / r.hertz); };  // the wave has ended, and is out of sight
    int          state = 0, bins = 0, blurred = 0;
    size_t       end = from;
    for (size_t i = from; i < count_ && (*this)[i].t0 < t1; ++i) {
        const Bin& b = (*this)[i];
        if (!std::isfinite(b.last[trace])) continue;
        ++bins, end = i + 1;
        const auto side = [&](float v) { return v < middle - band ? -1 : v > middle + band ? 1 : 0; };
        if (side(b.low[trace]) < 0 && side(b.high[trace]) > 0 && side(b.first[trace]) * side(b.last[trace]) >= 0) ++blurred;
        if (side(b.last[trace]) < 0) state = -1;
        else if (side(b.last[trace]) > 0) {
            if (state < 0) {  // it has risen: when was it in the middle?
                size_t k = i;
                while (k > from && (*this)[k].first[trace] > middle) --k;
                const Bin&   c = (*this)[k];
                const double u = c.last[trace] - c.first[trace], part = u != 0.0 ? std::clamp((middle - c.first[trace]) / u, 0.0, 1.0) : 0.0;
                // (An edge within one bin: the counting knows better when it was.)
                r.at.push_back(u > 0.5 * (high - low) && c.rises[trace] == 1 ? c.t0 + c.rise[trace] : c.t0 + part * (c.t1 - c.t0));
            }
            state = 1;
        }
    }
    // (A pulse that was cut short, here and there, blurs nothing.)
    if (20 * blurred > static_cast<int>(r.at.size()) || bins < 8 * static_cast<int>(r.at.size())) {
        r.at.clear();
        int    counted = 0;  // from the latest rise back to the first longer pause
        double first = 0.0, last = 0.0;
        for (size_t i = end; i-- > from;) {
            const Bin& b = (*this)[i];
            if (b.rises[trace] <= 0) continue;
            if (counted == 0) {
                if (!b.every[trace]) return r;
                r.every = b.every[trace], last = b.t0 + b.again[trace];
            } else if (counted > r.every && first - (b.t0 + b.again[trace]) > 2.5 * r.every * (last - first) / (counted - 1)) {
                break;
            }
            counted += b.rises[trace], first = b.t0 + b.rise[trace];
        }
        if (counted > r.every && last > first) r.hertz = (counted - 1) / (r.every * (last - first));
        return r.hertz > 0.0 && old(last) ? Rises{} : r;
    }
    if (r.at.size() == 2) {  // one period, if no other rise is missing before it and after it
        const double t = r.at[1] - r.at[0], begun = std::max(t0, from < count_ ? (*this)[from].t0 : t0);
        if (r.at[0] - begun < 1.2 * t && now - r.at[1] < 1.2 * t) r.every = 1, r.hertz = 1.0 / t;
        return r;
    }
    size_t begin = 0;
    r.every      = pattern(r.at.data(), r.at.size(), begin);
    if (!r.every) return r;
    r.at.erase(r.at.begin(), r.at.begin() + static_cast<std::ptrdiff_t>(begin));
    const size_t n = r.at.size() - 1, whole = n - n % static_cast<size_t>(r.every);
    r.hertz        = static_cast<double>(whole) / r.every / (r.at[n] - r.at[n - whole]);
    return old(r.at[n]) ? Rises{} : r;
}
double Record::still(int trace, double t1, double width) const {
    const double  t0 = std::max(from(), t1 - 3.0 * width);
    const Figures f  = figures(trace, t0, t1, false);
    if (!f.any) return -1.0;
    const Rises r = rises(trace, t0, t1, f.low, f.high);
    if (r.hertz <= 0.0 || r.at.empty()) return -1.0;
    // The pause before a rise tells which one of the period's it is.
    double longest = 0.0;
    for (size_t i = 1; i < r.at.size(); ++i) longest = std::max(longest, r.at[i] - r.at[i - 1]);
    for (size_t i = r.at.size(); i-- > 0;) {
        if (r.at[i] > t1 - width) continue;
        if (r.every == 1 || (i > 0 && r.at[i] - r.at[i - 1] > 0.95 * longest)) return r.at[i];
    }
    return -1.0;
}

// ---- Traces --------------------------------------------------------------------------------------------------------
void mainPins(const Part& p, int& a, int& b) {
    a = 0, b = p.kind().pins.size() > 1 ? 1 : 0;
    switch (p.is) {
        case Is::Npn: case Is::Pnp: case Is::Nmos: case Is::Pmos: b = 2; break;  // collector and emitter, drain and source
        case Is::VoltageGain: case Is::CurrentGain: a = 2, b = 3; break;
        case Is::OpAmp: case Is::Comparator: a = 2, b = 4; break;
        case Is::Timer: a = 2, b = 0; break;
        case Is::Regulator: a = 2, b = 1; break;
        case Is::Not: case Is::Schmitt: a = 0, b = 1; break;
        case Is::And: case Is::Or: case Is::Nand: case Is::Nor: case Is::Xor: a = 0, b = 2; break;
        case Is::FlipFlop: a = 0, b = 2; break;
        case Is::Bridge: a = 3, b = 4; break;
        case Is::Adc: a = 8, b = 15; break;
        case Is::Pendulum: a = p.kind().pin("M1+"), b = a + 1; break;
        case Is::Servo: a = 1, b = 2; break;
        case Is::Ultrasonic: a = 0, b = 3; break;
        case Is::Encoder: b = 4; break;
        case Is::Joystick: a = 2, b = 0; break;
        case Is::Pir: b = 2; break;
        case Is::Lcd16: a = 1, b = 0; break;
        case Is::GearStepper: a = 4, b = 0; break;
        case Is::Uln2003: a = 5, b = 4; break;
        case Is::Stepper: a = 2, b = 3; break;
        case Is::A4988: a = 8, b = 9; break;
        case Is::Rgb:  // in at red and out at the common leg, or the other way round
            a = 0, b = 3;
            if (p.get("common") > 0.5) std::swap(a, b);
            break;
        default:
            if (isBoard(p.is)) {
                const Board& k = boardOf(p.is);
                for (size_t i = 0; i < k.pins.size(); ++i) {
                    if (k.pins[i].foot == Foot::Five) a = static_cast<int>(i);
                    if (k.pins[i].foot == Foot::Ground) b = static_cast<int>(i);
                }
            }
    }
}

std::vector<Channel> channelsOf(const Sheet& s, const Nets& n) {
    std::vector<Channel> r;
    for (size_t i = 0; i < s.parts.size(); ++i) {
        const Part& p = s.parts[i];
        if (p.kind().pins.empty()) continue;
        if (p.is == Is::Probe) {
            if (!(p.trace & kTraceVolts)) continue;
            const int   net  = n.pins[i][0];
            std::string name = n.names[static_cast<size_t>(net)];
            // (a net without a name of its own is called by its probe)
            bool named = net == 0;
            for (const Part& q : s.parts) named = named || (q.is == Is::Label && !q.text.empty() && n.pins[static_cast<size_t>(&q - s.parts.data())][0] == net);
            r.push_back({p.id, kTraceVolts, "V(" + (named ? name : p.name) + ")", "V"});
            continue;
        }
        if (p.trace & kTraceVolts) r.push_back({p.id, kTraceVolts, p.is == Is::Voltmeter ? p.name : "V(" + p.name + ")", "V"});
        if (p.trace & kTraceAmps) r.push_back({p.id, kTraceAmps, p.is == Is::Ammeter ? p.name : "I(" + p.name + ")", "A"});
        if (p.trace & kTraceWatts) r.push_back({p.id, kTraceWatts, "P(" + p.name + ")", "W"});
    }
    return r;
}

void Live::retrace() {
    const std::vector<Channel> want = channelsOf(sheet_, nets_);
    auto                     same = [](const Channel& a, const Channel& b) { return a.part == b.part && a.what == b.what; };
    for (Channel& t : channels_) {
        const auto it = std::find_if(want.begin(), want.end(), [&](const Channel& w) { return same(w, t); });
        if (it == want.end()) t = Channel{};
        else t = *it;
    }
    for (const Channel& w : want) {
        if (std::any_of(channels_.begin(), channels_.end(), [&](const Channel& t) { return same(w, t); })) continue;
        const auto place = std::find_if(channels_.begin(), channels_.end(), [](const Channel& t) { return t.part == 0; });
        if (place == channels_.end()) break;
        *place = w;
        shown_[place - channels_.begin()] = std::numeric_limits<double>::quiet_NaN();
    }
}
double Live::channelNow(int place) const {
    const Channel& t = channels_[static_cast<size_t>(place)];
    const int    i = t.part ? sheet_.part(t.part) : -1;
    if (i < 0) return std::numeric_limits<double>::quiet_NaN();
    if (sheet_.parts[static_cast<size_t>(i)].is == Is::Probe) return net(nets_.pins[static_cast<size_t>(i)][0]);
    return t.what == kTraceVolts ? across(i) : t.what == kTraceAmps ? through(i) : watts(i);
}
Live::Means Live::means(int part) const {
    if (deviceOf(part) < 0) return {};
    const Peak& p = peaks_[static_cast<size_t>(part)];
    if (p.weight <= 0.0) return {across(part), through(part), watts(part), std::fabs(across(part)), std::fabs(through(part)), false, false};
    const double k = 1.0 / p.weight;
    return {p.sum.volts * k, p.sum.amps * k, p.sum.watts * k, std::sqrt(p.sum.rmsVolts * k), std::sqrt(p.sum.rmsAmps * k)};
}

// ---- What a meter shows ---------------------------------------------------------------------------------------------------
// The steps are long where the calculation allows it, some thirty of them to a period: straight lines from one to the next
// would cut the bends of a sine short, by a third of a percent. So the integrals take the bend into account, as far as this
// step and the one before agree about it: at a corner or a jump they do not.
void Live::Gauge::add(double t, double h, double volts, double amps, double watts, double width) {
    const double now[5] = {volts, amps, watts, volts * volts, amps * amps};
    if (!begun) std::copy(now, now + 5, was), begun = true;
    if (h > 0.0) {
        if (!count || back(0).t1 - back(0).t0 >= width) {
            if (bins.size() < kBins) bins.emplace_back();
            ++count;
            bins[(count - 1) % kBins]    = Bin{};
            bins[(count - 1) % kBins].t0 = t - h;
        }
        Bin& b = bins[(count - 1) % kBins];
        b.t1   = t;
        for (int i = 0; i < 5; ++i) {
            const double s = (now[i] - was[i]) / h, k = step > 0.0 ? 2.0 * (s - slope[i]) / (h + step) : 0.0;
            const double both = k * bend[i] > 0.0 ? (std::fabs(k) < std::fabs(bend[i]) ? k : bend[i]) : 0.0;
            b.sum[i] += h * (0.5 * (was[i] + now[i]) - h * h / 12.0 * both);
            slope[i] = s, bend[i] = k;
        }
        step = h;
    }
    std::copy(now, now + 5, was);
}

// From the rises through the middle, as a scope finds it: first of what was just now, then with more and more of what was
// before. The last periods must be alike, however many rises each of them has (up to four).
double Live::Gauge::period(int of) const {
    for (size_t look = 64;; look *= 3) {
        const size_t n = std::min({look, count, kBins});
        if (n < 8) return 0.0;
        auto   mean = [&](size_t k) { const Bin& b = back(k); return b.t1 > b.t0 ? b.sum[of] / (b.t1 - b.t0) : 0.0; };
        double lo = mean(0), hi = lo;
        for (size_t k = 1; k < n; ++k) lo = std::min(lo, mean(k)), hi = std::max(hi, mean(k));
        if (hi - lo > 1e-4 * std::max(std::fabs(lo), std::fabs(hi))) {
            const double  middle = 0.5 * (lo + hi), gap = 0.15 * (hi - lo);
            constexpr int kRises = 24;
            double        at[kRises] = {}, last = 0.0, then = 0.0;  // the latest rises, the last one first
            int           rises = 0;
            bool          below = false;
            for (size_t k = n; k-- > 0;) {
                const double m = mean(k), t = 0.5 * (back(k).t0 + back(k).t1);
                if (m < middle - gap) below = true;
                if (below && m >= middle) {
                    std::copy_backward(at, at + kRises - 1, at + kRises);
                    at[0] = then + (t - then) * (middle - last) / (m - last), rises = std::min(rises + 1, kRises), below = false;
                }
                last = m, then = t;
            }
            for (int m = 1; m <= 4 && rises > 2 * m; ++m) {
                double T    = at[0] - at[m];
                bool   good = back(0).t1 - at[0] < 1.3 * T;
                for (int j = 0; j < m; ++j) good = good && std::fabs((at[j] - at[j + 1]) - (at[j + m] - at[j + m + 1])) < 0.08 * T;
                if (!good) continue;
                int q = 2;  // over as many periods as there are alike: the more, the more exact
                for (T = 0.5 * (at[0] - at[2 * m]); (q + 1) * m < rises && std::fabs(at[q * m] - at[(q + 1) * m] - T) < 0.08 * T; ++q) T = (at[0] - at[(q + 1) * m]) / (q + 1);
                return T;
            }
        }
        if (n < look || n == kBins) return 0.0;
    }
}

// The moments in the middle count most (Hann's window), so that it hardly shows where the stretch begins and ends; over two
// whole periods such a mean has nothing left of the wave. A real meter follows what takes longer than some tenths of a second.
Live::Means Live::meter(int part) const {
    if (deviceOf(part) < 0) return {};
    const Gauge& g = peaks_[static_cast<size_t>(part)].gauge;
    if (!g.count) return {across(part), through(part), watts(part), std::fabs(across(part)), std::fabs(through(part)), false, false};
    const double T = std::max(g.period(0), g.period(1)), whole = 2.0 * T;
    const double span = T > 0.0 && T < std::max(0.4, 0.2 * gate_) ? whole * std::ceil(gate_ / whole - 1e-6) : gate_;
    const size_t n    = std::min(g.count, Gauge::kBins);
    const double now = g.back(0).t1, from = std::max(now - span, g.back(n - 1).t0);
    auto         share = [&](double t) { const double x = std::clamp((t - from) / (now - from), 0.0, 1.0); return x - std::sin(2.0 * kPi * x) / (2.0 * kPi); };
    double       sum[5] = {}, late[2] = {}, lately = 0.0;  // late: the squares in the last quarter
    for (size_t k = 0; k < n && g.back(k).t1 > from; ++k) {
        const Gauge::Bin& b = g.back(k);
        const double      w = (share(b.t1) - share(b.t0)) / (b.t1 - b.t0);
        for (int i = 0; i < 5; ++i) sum[i] += w * b.sum[i];
        if (b.t0 > now - 0.25 * span) late[0] += b.sum[3], late[1] += b.sum[4], lately += b.t1 - b.t0;
    }
    // (What has just been switched off has a mean near zero as well, but it no longer swings.)
    auto swings = [&](int i) { return sum[3 + i] > 9.0 * sum[i] * sum[i] && late[i] > 0.05 * sum[3 + i] * lately; };
    return {sum[0], sum[1], sum[2], std::sqrt(std::max(0.0, sum[3])), std::sqrt(std::max(0.0, sum[4])), swings(0), swings(1)};
}
double Live::pinPeak(int part, int pin, double& amps) const {
    const auto&  p = peaks_[static_cast<size_t>(part)].pins;
    const size_t k = static_cast<size_t>(pin);
    amps = k < p.size() ? p[k].clamp : 0.0;
    return k < p.size() ? p[k].volts : 0.0;
}
double Live::pinLoad(int part, int pin) const {
    const auto& p = peaks_[static_cast<size_t>(part)].pins;
    return static_cast<size_t>(pin) < p.size() ? p[static_cast<size_t>(pin)].load : 0.0;
}
// A current that jumps for a fraction of a nanosecond, such as the one that charges a coil's stray capacitance at a sharp
// edge, has no width that a scope could show: like a real one, it is made for changes up to a certain quickness. (Voltages
// need no such care: they do not get larger as an edge gets sharper.)
void Live::sample() {
    const double h = engine_->lastStep(), fade = std::exp(-h / window_), blur = 1.0 - std::exp(-h / std::min(1e-8, window_ / kPerWindow));
    double       v[Record::kMost];
    for (int k = 0; k < Record::kMost; ++k) {
        v[k] = channelNow(k);
        if (channels_[static_cast<size_t>(k)].part && channels_[static_cast<size_t>(k)].what != kTraceVolts) {
            if (std::isfinite(shown_[k]) && std::isfinite(v[k])) v[k] = shown_[k] + (v[k] - shown_[k]) * (h > 0.0 ? blur : 0.0);
            shown_[k] = v[k];
        }
    }
    record.add(engine_->time(), v, window_ / kPerWindow, h <= 0.0);  // (0: the step after a jump)
    for (size_t i = 0; i < peaks_.size(); ++i) {
        if (device_[i] < 0) continue;
        const int part = static_cast<int>(i);
        Peak&     p    = peaks_[i];
        p.now += (std::fabs(through(part)) - p.now) * blur;
        p.volts = std::max(p.volts, std::fabs(across(part)));
        p.amps  = std::max(p.amps, p.now);
        p.strain = std::max(p.strain, strain(part));
        p.mean  = p.mean * fade + (1.0 - fade) * engine_->device(device_[i]).heat();
        p.flow  = p.flow * fade + (1.0 - fade) * p.now;
        const double u = across(part), a = through(part), power = watts(part), w = 1.0 - fade;
        p.gauge.add(engine_->time(), h, u, a, power, gate_ / static_cast<double>(Gauge::kPerGate));
        if (sheet_.parts[i].is == Is::Rgb)
            for (int c = 0; c < 3; ++c) {
                Peak::Flow& q = p.colours[c];
                q.now += (std::fabs(amps(part, c)) - q.now) * blur;
                q.most = std::max(q.most, q.now), q.mean = q.mean * fade + w * q.now;
            }
        p.weight       = p.weight * fade + w;
        p.sum.volts    = p.sum.volts * fade + w * u, p.sum.rmsVolts = p.sum.rmsVolts * fade + w * u * u;
        p.sum.amps     = p.sum.amps * fade + w * a, p.sum.rmsAmps = p.sum.rmsAmps * fade + w * a * a;
        p.sum.watts    = p.sum.watts * fade + w * power;
        if (isBoard(sheet_.parts[i].is)) {
            const Board& b = boardOf(sheet_.parts[i].is);
            p.pins.resize(b.pins.size());
            const double g = volts(part, bottomOf(sheet_.parts[i])), lasts = 1.0 - std::exp(-h / 1e-3);
            for (size_t k = 0; k < b.pins.size(); ++k) {
                if (nets_.loose[i][k] || h <= 0.0) continue;
                Peak::Pin&   q    = p.pins[k];
                const double high = volts(part, static_cast<int>(k)) - g, takes = amps(part, static_cast<int>(k));
                q.volts = std::max(q.volts, static_cast<float>(high));
                if (high > b.logic + 0.4) q.clamp = std::max(q.clamp, static_cast<float>(takes));
                q.flow += static_cast<float>((std::fabs(takes) - q.flow) * lasts);
                q.load = std::max(static_cast<float>(q.load * fade), q.flow);
            }
        }
        if (engine_->time() > window_) p.most = std::max(p.most, p.mean);
    }
}

// ---- What there is to see ---------------------------------------------------------------------------------------------
const Device*   Live::device(int part) const { return deviceOf(part) < 0 ? nullptr : &static_cast<const Engine&>(*engine_).device(deviceOf(part)); }
Computer*       Live::computer(int part) { return deviceOf(part) < 0 ? nullptr : computerOf(&engine_->device(deviceOf(part))); }
const Computer* Live::computer(int part) const { return deviceOf(part) < 0 ? nullptr : computerOf(device(part)); }
Camera*         Live::camera(int part) { return deviceOf(part) < 0 ? nullptr : dynamic_cast<Camera*>(&engine_->device(deviceOf(part))); }
bool            Live::eraseOnCard(int part, const std::string& path) { return deviceOf(part) >= 0 && ckt::eraseOnCard(&engine_->device(deviceOf(part)), path) && (engine_->refresh(), true); }
double          Live::volts(int part, int pin) const {
    if (part < 0 || part >= static_cast<int>(nets_.pins.size())) return 0.0;
    // (an unwired pin of a computer has no net in the equations)
    return net(nets_.pins[static_cast<size_t>(part)][static_cast<size_t>(pin)]);
}
double Live::amps(int part, int pin) const { return deviceOf(part) < 0 ? 0.0 : engine_->amps(deviceOf(part), pin); }
double Live::across(int part) const {
    if (deviceOf(part) < 0 || sheet_.parts[static_cast<size_t>(part)].kind().pins.empty()) return 0.0;  // (a remote control has none)
    int a, b;
    mainPins(sheet_.parts[static_cast<size_t>(part)], a, b);
    return volts(part, a) - volts(part, b);
}
double Live::through(int part) const {
    if (deviceOf(part) < 0 || sheet_.parts[static_cast<size_t>(part)].kind().pins.empty()) return 0.0;
    const Is is = sheet_.parts[static_cast<size_t>(part)].is;
    int      a, b;
    mainPins(sheet_.parts[static_cast<size_t>(part)], a, b);
    if (isBoard(is) || is == Is::OpAmp || is == Is::Comparator || is == Is::Timer || is == Is::Regulator || is == Is::Bridge || is == Is::CurrentGain || is == Is::VoltageGain) return -amps(part, a);  // what its output gives
    if (is == Is::Battery || is == Is::Supply || is == Is::Sine || is == Is::Generator || is == Is::Solar || is == Is::CurrentSource) return -amps(part, a);  // what a source gives
    if (is == Is::Rgb) return a == 3 ? amps(part, a) : -amps(part, b);  // of all three colours together
    return amps(part, a);
}
double Live::watts(int part) const { return deviceOf(part) < 0 ? 0.0 : engine_->watts(deviceOf(part)); }
double Live::wireVolts(int w, bool end) const {
    if (w < 0 || w >= static_cast<int>(nets_.wires.size())) return 0.0;
    return net(end ? nets_.ends[static_cast<size_t>(w)] : nets_.wires[static_cast<size_t>(w)]);
}

Live::Balance Live::balance() const {
    Balance b;
    if (!engine_) return b;
    b.off  = engine_->airWatts();
    b.amps = engine_->residual();
    for (int k = 0; k < engine_->count(); ++k) b.off += engine_->watts(k), b.stored += engine_->device(k).stored(engine_->local(k).data());
    if (books_.weight <= 0.0 || books_.gives.size() != static_cast<size_t>(engine_->count())) return b;
    b.used = books_.used / books_.weight, b.kept = books_.kept / books_.weight;
    for (double g : books_.gives) (g > 0.0 ? b.given : b.kept) += std::fabs(g) / books_.weight;  // (a battery that is being charged keeps it)
    return b;
}

// A voltage at the input of a transistor strains a gate either way, a base only in reverse.
double Live::strain(int part) const {
    switch (sheet_.parts[static_cast<size_t>(part)].is) {
        case Is::Npn: return std::max(0.0, volts(part, 2) - volts(part, 1));
        case Is::Pnp: return std::max(0.0, volts(part, 1) - volts(part, 2));
        case Is::Nmos: case Is::Pmos: return std::fabs(volts(part, 1) - volts(part, 2));
        default: return 0.0;
    }
}

std::vector<Limit> Live::limits(int part) const {
    std::vector<Limit> r;
    const Device*      d = device(part);
    if (!d) return r;
    const Part& p = sheet_.parts[static_cast<size_t>(part)];
    const Peak& k = peaks_[static_cast<size_t>(part)];
    auto        v = [&](const char* key) { return p.get(key); };
    const double a = std::fabs(through(part)), u = std::fabs(across(part)), heat = k.mean, whole = std::max(1e-9, k.weight);
    auto         volts = [&](double allowed) { r.push_back({"Voltage", u, k.volts, allowed, "V", u, u}); };
    auto         amps  = [&](double allowed) { r.push_back({"Current", a, k.amps, allowed, "A", k.flow, k.weight > 0.0 ? k.flow / whole : a, true}); };
    auto         largest = [&](const char* what, int from, int to, double allowed) {  // of the currents at these pins
        double now = 0.0;
        for (int pin = from; pin < to; ++pin) now = std::max(now, std::fabs(this->amps(part, pin)));
        r.push_back({what, now, now, allowed, "A", now, now});
    };
    auto         warm  = [&](const char* what, double allowed) { r.push_back({what, d->celsius(), d->celsius(), allowed, kCelsius, d->celsius(), d->celsius()}); };
    auto         power = [&](double allowed) { r.push_back({"Heat", heat, std::max(heat, k.most), allowed, "W", heat, k.weight > 0.0 ? heat / whole : d->heat(), true}); };
    switch (p.is) {
        case Is::Resistor: case Is::Pot: case Is::Speaker: power(v("watts")); break;
        case Is::Capacitor: case Is::Electrolytic: volts(v("volts")); break;
        case Is::Diode: amps(v("amps")); break;
        case Is::Zener: power(v("heat")); break;
        case Is::Led: amps(v("amps")); break;
        case Is::Rgb:
            for (int c = 0; c < 3; ++c) {
                static const char* const kNames[3] = {"Red", "Green", "Blue"};
                const Peak::Flow&        q         = k.colours[c];
                const double             now       = std::fabs(this->amps(part, c));
                r.push_back({kNames[c], now, q.most, v("amps"), "A", q.mean, k.weight > 0.0 ? q.mean / whole : now, true});
            }
            break;
        case Is::Npn: case Is::Pnp: case Is::Nmos: case Is::Pmos: {
            amps(v("amps")), volts(v("volts")), power(v("heat"));
            const bool   mos = p.is == Is::Nmos || p.is == Is::Pmos;
            const double now = strain(part);
            r.push_back({mos ? "Gate" : "Base, in reverse", now, std::max(now, k.strain), v(mos ? "gate" : "ebo"), "V", now, now});
            break;
        }
        case Is::Fuse: amps(v("amps")); break;
        case Is::Supply: amps(v("amps")); break;
        case Is::Inductor:
            if (v("sat") > 0.0) amps(v("sat"));
            break;
        case Is::OpAmp: case Is::Timer: case Is::Regulator: case Is::Bridge: amps(v("amps")); break;
        case Is::Lamp: case Is::Motor: volts(v("volts")); break;
        case Is::Pendulum: warm("The hotter motor", kMotorEnd); break;
        case Is::GearStepper: amps(2.0 * v("volts") / v("ohms")), warm("Its windings", 130.0); break;
        case Is::Stepper: largest("Winding", 0, 4, v("amps")), warm("Its windings", 130.0); break;
        case Is::Uln2003: largest("One channel", 6, 10, 0.5), warm("The chip", 150.0); break;
        case Is::A4988: volts(35.0), largest("One output", 10, 14, 2.0), warm("The chip", 165.0); break;
        case Is::Lcd16: {
            const double now = std::fabs(this->amps(part, p.kind().pin("A"))), mean = seenLight(part) * v("amps");
            r.push_back({"Its light", now, now, v("amps"), "A", mean, mean, true});
            break;
        }
        case Is::Relay: {
            const double c = std::fabs(this->amps(part, 2));
            r.push_back({"Contact", c, c, v("amps"), "A", c, c});
            break;
        }
        default: break;
    }
    if (isBoard(p.is)) {
        const Board& b = boardOf(p.is);
        double       most = 0.0, all = 0.0;
        for (size_t i = 0; i < b.pins.size(); ++i) {
            if (b.pins[i].foot != Foot::Gpio) continue;
            const double pin = std::fabs(this->amps(part, static_cast<int>(i)));
            most = std::max(most, pin), all += pin;
        }
        r.push_back({"One pin", most, most, b.pinAmps, "A", most, most});
        r.push_back({"All pins", all, all, b.allAmps, "A", all, all});
    }
    return r;
}

std::vector<Event> Live::events() {
    std::vector<Event> r;
    r.swap(events_);
    if (!engine_) return r;
    if (const int net = engine_->spark(); net > 0 && sparks_.insert(net).second) {
        Event e{Event::Spark, time(), 0, "A spark has jumped off a wire: more than 8 kV. A coil whose current is cut off does this; a diode across the coil catches it."};
        for (size_t i = 0; i < sheet_.parts.size() && !e.part; ++i)
            for (size_t k = 0; k < nets_.pins[i].size(); ++k)
                if (nets_.pins[i][k] == net && device_[i] >= 0) e.part = sheet_.parts[i].id;
        r.push_back(e);
    }
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const Part&   p = sheet_.parts[i];
        const Device* d = device(static_cast<int>(i));
        if (!d) continue;
        if (!d->fault.empty() && said_[p.id] != d->fault) r.push_back({isBoard(p.is) ? Event::Board : Event::Burnt, time(), p.id, p.name + ": " + d->fault});
        said_[p.id] = d->fault;
        if (const Computer* c = engine_->tooLarge() ? nullptr : computer(static_cast<int>(i))) {  // (in a circuit that is refused nothing runs)
            int& times = restarts_[p.id];
            if (c->restarts() > times) r.push_back({Event::Board, time(), p.id, p.name + " restarted: its 5 V supply fell to " + showValue(c->lowest(), "V", 3) + "."});
            times = c->restarts();
            const std::string text = c->mistake().text.empty() || c->asks() ? std::string() : (c->mistake().line > 0 ? "line " + std::to_string(c->mistake().line) + ": " : std::string()) + c->mistake().text;
            if (!text.empty() && mistakes_[p.id] != text) r.push_back({Event::Script, time(), p.id, p.name + ", " + text});
            mistakes_[p.id] = text;
        }
    }
    return r;
}

void Live::hold(int id, int what, double x, double y) {
    const int at = deviceOf(sheet_.part(id));
    if (at >= 0) engine_->device(at).hold(what, x, y);
}

const std::string& Live::error() const { return engine_ ? engine_->error() : none_; }
int                Live::errorPart() const {
    if (!engine_ || engine_->errorDevice() < 0) return 0;
    for (size_t i = 0; i < device_.size(); ++i)
        if (device_[i] == engine_->errorDevice()) return sheet_.parts[i].id;
    return 0;
}

// ---- Building ------------------------------------------------------------------------------------------------------------
Part Live::real(const Part& p) const {
    Part q = p;
    if (isBoard(p.is)) {
        const auto it = running_.find(p.id);
        if (it != running_.end()) q.text = it->second.text, q.files = it->second.files;
    }
    const int dice = static_cast<int>(sheet_.option("dice", 0.0));
    if (dice <= 0) return q;
    auto off = [&](const char* key, double share) {
        const int f = p.kind().field(key);
        if (f >= 0) q.v[static_cast<size_t>(f)] = p.v[static_cast<size_t>(f)] * std::max(0.05, 1.0 + share * chance(dice, p.id, f));
    };
    const double tol = p.kind().field("tol") >= 0 ? 0.01 * p.get("tol") : 0.0;
    switch (p.is) {
        case Is::Resistor: off("ohms", tol); break;
        case Is::Capacitor: case Is::Electrolytic: off("farads", tol); break;
        case Is::Inductor: off("henries", tol); break;
        case Is::Npn: case Is::Pnp: off("beta", 0.5); break;
        case Is::Nmos: case Is::Pmos: off("threshold", 0.25); break;
        case Is::Led: case Is::Zener: off("volts", 0.05); break;
        case Is::Rgb: off("vr", 0.05), off("vg", 0.05), off("vb", 0.05), off("lr", 0.25), off("lg", 0.25), off("lb", 0.25); break;
        case Is::OpAmp: case Is::Comparator: q.put("offset", p.get("offset") * chance(dice, p.id, 1)); break;
        default: break;
    }
    return q;
}

void Live::build(bool keep) {
    std::unique_ptr<Engine>  old      = std::move(engine_);
    const std::vector<int>   oldPlace = device_;
    std::map<int, int>       before;  // part's id -> device of the old engine
    if (old && keep)
        for (int k = 0; k < old->count(); ++k)
            if (old->device(k).part > 0 && !fresh_.count(old->device(k).part)) before[old->device(k).part] = k;
    fresh_.clear();
    sparks_.clear();
    engine_                   = std::make_unique<Engine>();
    hub_                      = std::make_unique<Hub>();
    engine_->accuracy.longest = window_ / 400.0;
    const double air          = sheet_.option("celsius", 25.0);
    device_.assign(sheet_.parts.size(), -1);
    wireDevice_.clear();
    std::vector<int> kept;  // for each device: the one it goes on from, or -1
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const Part& p = sheet_.parts[i];
        if (!hasDevice(p.is)) continue;
        if (isBoard(p.is) && !running_.count(p.id)) running_[p.id] = {p.text, p.files};
        const Part              r = real(p);
        std::unique_ptr<Device> d = makeDevice(r);
        d->part = p.id, d->ambient = air;
        if (Computer* c = computerOf(d.get())) c->leads(doors);
        d->set(r);
        d->join(*hub_);
        std::vector<int>  at = nets_.pins[i];
        std::vector<char> used(at.size());
        Computer*         c  = computerOf(d.get());
        for (size_t k = 0; k < at.size(); ++k) {
            used[k] = !nets_.loose[i][k];
            if (c && !used[k]) at[k] = 0;
        }
        d->wired(used);
        device_[i] = engine_->add(std::move(d), at);
        if (c) engine_->addAgent(c, device_[i]);
        const auto it = before.find(p.id);
        kept.push_back(it != before.end() ? it->second : -1);
    }
    if (nets_.apart)
        for (size_t w = 0; w < sheet_.wires.size(); ++w) {
            Part q = makePart(Is::Wire);
            q.put("metres", sheet_.length(sheet_.wires[w]) * kStep), q.put("diameter", kCable);
            std::unique_ptr<Device> d = makeDevice(q);
            d->part = -sheet_.wires[w].id, d->ambient = air;
            d->set(q);
            wireDevice_.push_back(engine_->add(std::move(d), {nets_.wires[w], nets_.ends[w]}));
            kept.push_back(-1);
        }
    engine_->build(nets_.count);
    std::vector<std::vector<double>> from;
    if (old && keep) {
        from.resize(static_cast<size_t>(engine_->count()));
        for (int k = 0; k < engine_->count(); ++k) {
            const int o = kept[static_cast<size_t>(k)];
            if (o < 0 || typeid(engine_->device(k)) != typeid(old->device(o))) continue;
            if (!engine_->device(k).resumes(old->device(o))) {  // (what burnt is a new part now: its heat and the voltage across its gap are gone)
                kept[static_cast<size_t>(k)] = -1;
                continue;
            }
            engine_->device(k).inherit(old->device(o));
            from[static_cast<size_t>(k)] = old->local(o);
        }
    }
    const double t = old && keep ? old->time() : 0.0;
    tune(t);
    engine_->start(t, from);
    if (!(old && keep)) {
        record.clear();
        if (sheet_.option("settled", 0.0) > 0.5) engine_->rest();
    }
    std::vector<Peak> peaks(sheet_.parts.size());
    if (keep)
        for (size_t i = 0; i < sheet_.parts.size(); ++i)
            if (device_[i] >= 0 && kept[static_cast<size_t>(device_[i])] >= 0)
                for (size_t j = 0; j < oldPlace.size() && j < peaks_.size(); ++j)
                    if (oldPlace[j] == kept[static_cast<size_t>(device_[i])]) peaks[i] = peaks_[j];
    peaks_.swap(peaks);
    lookAround();
}

void Live::settleDown() {
    // Two moments, so short that nothing but the jump itself happens in them.
    for (int i = 0; i < 2 && error().empty() && engine_->count() > 0; ++i) engine_->step(engine_->time() + 2.0 * engine_->accuracy.finest());
}

void Live::update(const Sheet& s) {
    const Sheet was  = std::move(sheet_);
    const Nets  old  = std::move(nets_);
    const bool  dice = was.option("dice", 0.0) != s.option("dice", 0.0), air = was.option("celsius", 25.0) != s.option("celsius", 25.0);
    sheet_ = s;
    nets_  = sheet_.nets(sheet_.option("wires", 0.0) > 0.5);
    for (auto it = running_.begin(); it != running_.end();) it = sheet_.part(it->first) < 0 ? running_.erase(it) : std::next(it);
    for (auto it = said_.begin(); it != said_.end();) it = sheet_.part(it->first) < 0 ? said_.erase(it) : std::next(it);
    bool same = engine_ && fresh_.empty() && was.parts.size() == sheet_.parts.size() && old.pins == nets_.pins && old.loose == nets_.loose && old.apart == nets_.apart
             && (!nets_.apart || (old.wires == nets_.wires && old.ends == nets_.ends));
    for (size_t i = 0; same && i < sheet_.parts.size(); ++i) same = was.parts[i].id == sheet_.parts[i].id && was.parts[i].is == sheet_.parts[i].is;
    bool touched = false;
    if (same) {
        for (size_t i = 0; i < sheet_.parts.size() && same; ++i) {
            const Part &a = was.parts[i], &b = sheet_.parts[i];
            if (device_[i] < 0) continue;
            Device& d = engine_->device(device_[i]);
            if (air) d.ambient = sheet_.option("celsius", 25.0);
            if (b.is == Is::Camera) {  // (it sees something else now; no current feels that)
                if (a.v != b.v || a.text != b.text || !(a.files == b.files)) d.set(b);
                continue;
            }
            if (a.v == b.v && a.pressed == b.pressed && a.model == b.model && !dice && !air && (b.is != Is::SdCard || a.files == b.files)) continue;
            const Part r = real(b);
            if (!d.fits(r)) same = false;
            else d.set(r), touched = true;
            peaks_[i] = Peak{};
            // (A sensor may be warmed up without its bus becoming another one.)
            const bool pulls = b.kind().field("pull") >= 0 && a.get("pull") != b.get("pull");
            if (i < carries_.size() && carries_[i] && (!isModule(b.is) || pulls)) hub_->renew();
        }
        for (size_t w = 0; same && nets_.apart && w < sheet_.wires.size(); ++w) {
            if (was.length(was.wires[w]) == sheet_.length(sheet_.wires[w])) continue;
            Part q = makePart(Is::Wire);
            q.put("metres", sheet_.length(sheet_.wires[w]) * kStep), q.put("diameter", kCable);
            engine_->device(wireDevice_[w]).set(q);
            touched = true, hub_->renew();
        }
    }
    if (!same) build(engine_ != nullptr), touched = true;
    else if (touched) engine_->refresh();
    if (touched) {
        settleDown(), books_ = Books{};
        if (same) eye_.renew();
        else eye_ = Eye{};
    }
    weave();
    retrace();
    lookAround();
    tune(time());
    measureWires();
}
void Live::restart() {
    air_.clear();
    running_.clear(), said_.clear(), restarts_.clear(), mistakes_.clear(), events_.clear();
    build(false);
    settleDown();
    eye_ = Eye{}, books_ = Books{};
    record.clear();
    measureWires();
}
// Who can be heard in the air: the routers, and every computer that has a radio.
void Live::tune(double t) {
    air_.epoch = static_cast<double>(kNoon);
    std::vector<int> gone;
    for (const auto& [id, s] : air_.stations())
        if (id > 0 && sheet_.part(id) < 0) gone.push_back(id);
    for (int id : gone) air_.remove(id, t);
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const Part& p = sheet_.parts[i];
        if (p.is == Is::Router) {
            const bool        known = air_.find(p.id) != nullptr;
            const size_t      line  = p.text.find('\n');
            const std::string name  = p.text.substr(0, line), word = line == std::string::npos ? "" : p.text.substr(line + 1);
            const Address     base  = 0xC0A80000u | static_cast<Address>(p.get("lan")) << 8;
            Air::Station&     s     = air_.station(p.id);
            s.router = true, s.part = p.name, s.name = s.given = "router", s.metres = 0.0, s.mac = 0xE848B8000000ull + static_cast<unsigned>(p.id);
            s.voice  = {30e6, 3e-4, 262144, 0.0, 3.0, false, 1000, 1000};
            air_.serves(p.id, p.get("broker") > 0.5, t);
            if (p.get("on") < 0.5) {
                if (s.on) air_.quiet(p.id, t, true);
            } else if (!s.on || s.cell != name || s.word != word || s.base != base) {
                s.on = true, air_.opens(p.id, name, word, base, known ? t + 2.0 : t);  // (one that is switched on needs a while)
            }
        } else if (Computer* c = computer(static_cast<int>(i)); c && hasRadio(p.is)) {
            const Board&  b = boardOf(p.is);
            const int     k = placeInNetwork(p);
            Air::Station& s = air_.station(p.id);
            s.part = p.name, s.number = k, s.metres = p.get("metres"), s.voice = b.radio.voice, s.homely = b.fixed > 0.0;
            s.mac  = b.radio.maker << 24 | static_cast<unsigned>(k ? k : 512 + p.id);
            // The name of a Raspberry Pi was chosen by whoever has set it up; the others get theirs from their program.
            std::string name;
            if (isPico(p.is)) name = "picow";
            else if (!s.homely) name = "esp32-" + macText(s.mac).substr(9, 2) + macText(s.mac).substr(12, 2) + macText(s.mac).substr(15, 2);
            else if (k) name = "raspberrypi" + (k == 101 ? "" : std::to_string(k - 100));
            else
                for (char x : p.name) name += x >= 'A' && x <= 'Z' ? static_cast<char>(x + 32) : x == '_' ? '-' : x;
            if (s.name == s.given) s.name = name;
            s.given = name;
            if (s.homely && s.on) s.local = s.name;
            c->tunes(air_, t);
        }
    }
    air_.check(t);
}
void Live::program(int id) {
    const int i = sheet_.part(id);
    if (i >= 0) program(id, sheet_.parts[static_cast<size_t>(i)].text, sheet_.parts[static_cast<size_t>(i)].files);
}
void Live::program(int id, const std::string& text, const Files& files) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    running_[id] = {text, files};
    if (Computer* c = computer(i)) {
        c->set(real(sheet_.parts[static_cast<size_t>(i)]));
        c->again();
        mistakes_.erase(id);
        engine_->jump();
    }
}
bool Live::edited(int id) const {
    const int  i  = sheet_.part(id);
    const auto it = running_.find(id);
    return i >= 0 && it != running_.end() && !sameProgram(it->second.text, it->second.files, sheet_.parts[static_cast<size_t>(i)].text, sheet_.parts[static_cast<size_t>(i)].files);
}
void Live::replace(int id) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    fresh_.insert(id);
    said_.erase(id), restarts_.erase(id), mistakes_.erase(id);
    build(true);
    peaks_[static_cast<size_t>(i)] = Peak{};
    settleDown();
    measureWires();
}
void Live::forget() { std::fill(peaks_.begin(), peaks_.end(), Peak{}); }

void Live::window(double seconds) {
    window_ = seconds;
    if (engine_) engine_->accuracy.longest = window_ / 400.0;
    lookAround();
}

// A bus may only be used in one go, instead of edge by edge, if nobody would miss the edges: neither a probe nor a part that
// is no part of a bus, such as a counter or an LED.
void Live::lookAround() {
    if (!engine_ || device_.size() != sheet_.parts.size()) return;
    std::vector<std::vector<std::pair<int, int>>> on(static_cast<size_t>(nets_.count) + 1);  // by net: the parts and pins there
    // A supply; a probe looks at it; a part that only tells high from low hangs there, or one that needs its voltage exactly.
    std::vector<char> firm(static_cast<size_t>(nets_.count) + 1, 0), seen(firm), exact(firm);
    std::vector<int>  logic(firm.size(), 0);
    firm[0] = 1;
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const Part& p = sheet_.parts[i];
        for (size_t k = 0; k < nets_.pins[i].size(); ++k) {
            const size_t n = static_cast<size_t>(nets_.pins[i][k]);
            on[n].emplace_back(static_cast<int>(i), static_cast<int>(k));
            if (givesEnergy(p.is) && !isBoard(p.is)) firm[n] = 1;
            if (isBoard(p.is) && boardOf(p.is).pins[k].foot != Foot::Gpio && !nets_.loose[i][k]) firm[n] = 1;
            const Device* d     = device(static_cast<int>(i));
            const int     level = d ? d->digital(static_cast<int>(k)) : 0;
            if (p.is == Is::Probe || (level == 2 ? p.trace & ~kTraceAmps : p.trace) != 0) seen[n] = 1;
            if (level) logic[n] = logic[n] ? std::min(logic[n], level) : level;
            else if (p.is != Is::Resistor && p.is != Is::Wire && p.is != Is::Switch && p.is != Is::Button && p.is != Is::Label && !isBoard(p.is)) exact[n] = 1;
        }
    }
    for (size_t n = 1; n < logic.size(); ++n)
        if (exact[n] || seen[n] || firm[n]) logic[n] = 0;
    engine_->ease(logic);
    // What stands before the cameras: the double pendulum that is closest.
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const Part& p = sheet_.parts[i];
        if (p.is != Is::Camera) continue;
        const Part*   swings = nullptr;
        const Device* of     = nullptr;
        int           best   = 0;
        for (size_t k = 0; k < sheet_.parts.size(); ++k) {
            const Part& q   = sheet_.parts[k];
            const int   far = std::abs(q.at.x - p.at.x) + std::abs(q.at.y - p.at.y);
            if (q.is == Is::Pendulum && (!swings || far < best)) swings = &q, of = device(static_cast<int>(k)), best = far;
        }
        Camera& c = dynamic_cast<Camera&>(engine_->device(deviceOf(static_cast<int>(i))));
        c.joined  = false;
        if (swings) c.faces(of, swings->get("length1"), swings->get("length2"), swings->get("ball1"), swings->get("ball2"));
        else c.faces(nullptr, 1.0, 1.0, 1.0, 1.0);
    }
    partners_.assign(sheet_.parts.size(), {});
    reach_.assign(sheet_.parts.size(), {});
    carries_.assign(sheet_.parts.size(), 0);
    glimpses_.clear();
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        Computer* c = computer(static_cast<int>(i));
        if (!c) continue;
        std::vector<int>& mates = partners_[i];
        std::vector<double> looks(nets_.pins[i].size(), 0.0);
        std::vector<char>   lonely(nets_.pins[i].size(), 1);
        std::vector<int>    leads(nets_.pins[i].size(), -1);
        std::vector<std::vector<Listener*>> there(nets_.pins[i].size()), from(there);
        for (size_t k = 0; k < looks.size(); ++k) {
            if (nets_.loose[i][k] || boardOf(sheet_.parts[i].is).pins[k].gpio < 0) continue;
            // From net to net, through what only passes a signal on.
            std::vector<int> ways{nets_.pins[i][k]};
            char             bus = 0;
            for (size_t w = 0; w < ways.size() && w < 40; ++w) {
                const size_t n = static_cast<size_t>(ways[w]);
                if (seen[n]) looks[k] = window_, glimpses_.push_back({ways[w], static_cast<int>(i), static_cast<int>(k)});
                for (const auto& [part, pin] : on[n]) {
                    const Part& p     = sheet_.parts[static_cast<size_t>(part)];
                    int         other = -1;
                    if (const int at = deviceOf(part); at >= 0 && part != static_cast<int>(i))
                        if (Listener* who = dynamic_cast<Listener*>(&engine_->device(at)); who && who->talks()) {
                            if (const int lead = who->lead(pin); lead >= 0) leads[k] = leads[k] == -1 ? lead : -2;
                            std::vector<Listener*>& all = who->answersAt(pin) ? from[k] : there[k];
                            if (std::find(all.begin(), all.end(), who) == all.end()) {
                                all.push_back(who);
                                if (!who->speaks() || (bus && bus != who->speaks())) lonely[k] = 0;
                                bus = who->speaks();
                                if (std::find(mates.begin(), mates.end(), part) == mates.end()) mates.push_back(part);
                            }
                        }
                    switch (p.is) {
                        case Is::Resistor: case Is::Inductor: case Is::Switch: case Is::Button: case Is::Fuse: case Is::Wire: other = 1 - pin; break;
                        case Is::Nmos: case Is::Pmos: other = p.kind().pin(pin == p.kind().pin("D") ? "S" : "D"); break;
                        case Is::Capacitor: case Is::Diode: case Is::Zener: case Is::Probe: case Is::Voltmeter: case Is::Label: case Is::Note: case Is::Ground: break;
                        default:
                            if (isBoard(p.is) ? (part != static_cast<int>(i) || pin != static_cast<int>(k)) && boardOf(p.is).pins[static_cast<size_t>(pin)].foot == Foot::Gpio
                                              : !isModule(p.is) && p.is != Is::Adc) lonely[k] = 0;  // (another pin of a computer sees every edge)
                    }
                    if (other < 0 || other >= static_cast<int>(nets_.pins[static_cast<size_t>(part)].size())) continue;
                    const int to = nets_.pins[static_cast<size_t>(part)][static_cast<size_t>(other)];
                    if (!firm[static_cast<size_t>(to)] && std::find(ways.begin(), ways.end(), to) == ways.end()) ways.push_back(to);
                }
            }
            reach_[i].insert(reach_[i].end(), ways.begin(), ways.end());
            if (there[k].empty() && from[k].empty()) continue;
            for (int n : ways)
                for (const auto& q : on[static_cast<size_t>(n)]) carries_[static_cast<size_t>(q.first)] = 1;
        }
        std::sort(reach_[i].begin(), reach_[i].end());
        reach_[i].erase(std::unique(reach_[i].begin(), reach_[i].end()), reach_[i].end());
        if (c->watched(looks, lonely, leads, there, from)) engine_->jump();
        std::vector<Camera*> cameras;
        for (size_t k = 0; k < looks.size(); ++k) {
            if (nets_.loose[i][k] || boardOf(sheet_.parts[i].is).pins[k].foot != Foot::Camera) continue;
            for (const auto& [part, pin] : on[static_cast<size_t>(nets_.pins[i][k])])
                if (sheet_.parts[static_cast<size_t>(part)].is == Is::Camera) cameras.push_back(dynamic_cast<Camera*>(&engine_->device(deviceOf(part)))), cameras.back()->joined = true;
        }
        if (c->sees(cameras)) mistakes_.erase(sheet_.parts[i].id), engine_->jump();
    }
}

std::vector<Live::Neighbour> Live::callees(int part) const {
    std::vector<Neighbour> all;
    if (part < 0 || part >= static_cast<int>(reach_.size()) || nets_.pins.size() != sheet_.parts.size()) return all;
    const std::vector<int>& mine = reach_[static_cast<size_t>(part)];
    const auto reached = [&](size_t other, int pin) {
        const std::vector<int>& pins = nets_.pins[other];
        return pin >= 0 && pin < static_cast<int>(pins.size()) && !nets_.loose[other][static_cast<size_t>(pin)] && std::binary_search(mine.begin(), mine.end(), pins[static_cast<size_t>(pin)]);
    };
    for (size_t k = 0; k < sheet_.parts.size(); ++k) {
        const Computer* const c = static_cast<int>(k) == part ? nullptr : computer(static_cast<int>(k));
        for (int port = 0; c && port < 2; ++port)
            if (const Computer::Attending a = c->attending(port); a.address >= 0 && reached(k, a.sda) && reached(k, a.scl)) all.push_back({static_cast<int>(k), port});
    }
    return all;
}

Unseen Live::hidden(int net) const {
    Unseen all;
    for (const Glimpse& g : glimpses_)
        if (const Computer* c = g.net == net ? computer(g.part) : nullptr) {
            const Unseen one = c->hidden(g.pin, time());
            if (one.each > 0.0) all.each = std::max(all.each, one.each), all.most = all.most > 0.0 ? std::min(all.most, one.most) : one.most;
        }
    return all;
}

double Live::blind() const {
    double rest = 0.0;
    for (const Glimpse& g : glimpses_)
        if (const Computer* c = computer(g.part)) rest = std::max(rest, c->blind(g.pin, time()));
    return rest;
}
void Live::skip(double budget) {
    const double rest = blind();
    if (rest <= 0.0) return;
    double&      longest = engine_->accuracy.longest;
    const double was     = longest;
    longest              = std::max(was, 0.02 * rest);
    run(rest, budget);
    longest = was;
}

double Live::run(double seconds, double budget) {
    if (!engine_ || engine_->count() == 0 || !error().empty()) return 0.0;
    const Dust   swept;
    const auto   begun = std::chrono::steady_clock::now();
    const double from = engine_->time(), until = from + seconds;
    if (books_.source.size() != static_cast<size_t>(engine_->count())) {
        books_ = Books{};
        books_.source.assign(static_cast<size_t>(engine_->count()), 0);
        for (size_t i = 0; i < sheet_.parts.size(); ++i)
            if (device_[i] >= 0) books_.source[static_cast<size_t>(device_[i])] = givesEnergy(sheet_.parts[i].is);
    }
    eye_.begin(*engine_), books_.begin(*engine_);
    for (const int d : device_)
        if (Computer* c = d >= 0 ? computerOf(&engine_->device(d)) : nullptr) c->begins(budget);
    const int often = engine_->unknowns() > 200 ? 1 : 8;  // (a look at the clock is nothing beside a step of a large circuit)
    for (int n = 1; engine_->time() < until; ++n) {
        if (!engine_->step(until)) break;
        sample();
        eye_.add(*engine_), books_.add(*engine_);
        if (n % often == 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count() > budget) break;
    }
    eye_.end(persists_), books_.end(*engine_, window_);
    return engine_->time() - from;
}

// ---- The means over one picture --------------------------------------------------------------------------------------------------
void Live::Eye::begin(const Engine& e) {
    const size_t devices = static_cast<size_t>(e.count());
    first.assign(devices + 1, 0);
    for (size_t k = 0; k < devices; ++k) first[k + 1] = first[k] + e.device(static_cast<int>(k)).pins;
    for (std::vector<double>* v : {&sums[0], &sums[1], &peakNow}) v->assign(static_cast<size_t>(e.nets()) + 1, 0.0);
    sums[2].assign(static_cast<size_t>(first[devices]), 0.0);
    sums[3].assign(devices, 0.0);
    mixers.clear();
    for (size_t k = 0; k < devices; ++k)
        if (e.device(static_cast<int>(k)).coloured()) mixers.push_back(static_cast<int>(k));
    sums[4].assign(3 * mixers.size(), 0.0);
    time = 0.0;
}
void Live::Eye::add(const Engine& e) {
    const double h = e.lastStep();
    if (!(h > 0.0)) return;
    for (size_t n = 1; n < peakNow.size(); ++n) {
        const double v = e.volts(static_cast<int>(n));
        sums[v < 0.0 ? 1 : 0][n] += h * std::fabs(v);
        peakNow[n] = std::max(peakNow[n], std::fabs(v));
    }
    for (size_t k = 0; k + 1 < first.size(); ++k) {
        for (int i = first[k]; i < first[k + 1]; ++i) sums[2][static_cast<size_t>(i)] += h * e.amps(static_cast<int>(k), i - first[k]);
        sums[3][k] += h * e.device(static_cast<int>(k)).seen(kGlow);
    }
    for (size_t k = 0; k < sums[4].size(); ++k) sums[4][k] += h * e.device(mixers[k / 3]).seen(static_cast<Seen>(kRed + static_cast<int>(k % 3)));
    time += h;
}
void Live::Eye::end(double persists) {
    if (!(time > 0.0)) return;  // (nothing has happened: what was seen last still holds)
    peak = peakNow, past = false;
    std::vector<double>* const to[3] = {&above, &below, &amps};
    for (int i = 0; i < 3; ++i) {
        to[i]->resize(sums[i].size());
        for (size_t k = 0; k < sums[i].size(); ++k) (*to[i])[k] = sums[i][k] / time;
    }
    // Light comes and goes in two stages, so that pulses which are too fast for an eye merge, whether a picture takes in two of them or a tenth of one.
    const double fresh = persists > 0.0 ? 1.0 - std::exp(-time / persists) : 1.0;
    for (int i = 0; i < 2; ++i) {
        const std::vector<double>& s = sums[3 + i];
        std::vector<double>&       a = early[i], &b = i ? colours : light;
        const bool                 begins = a.size() != s.size();
        a.resize(s.size()), b.resize(s.size());
        for (size_t k = 0; k < s.size(); ++k) {
            const double mean = s[k] / time;
            a[k] = begins ? mean : a[k] + fresh * (mean - a[k]);
            b[k] = begins ? mean : b[k] + fresh * (a[k] - b[k]);
        }
    }
}
void Live::Eye::renew() {
    for (std::vector<double>* v : {&above, &below, &amps, &peak}) v->clear();
    past = true;
}
Live::NetLook Live::seenNet(int n) const {
    const size_t i = static_cast<size_t>(n);
    if (n > 0 && i < eye_.above.size()) return {eye_.above[i], eye_.below[i], eye_.peak[i]};
    const double v = net(n);
    return {std::max(v, 0.0), std::max(-v, 0.0), std::fabs(v)};
}

// ---- Where the energy goes ---------------------------------------------------------------------------------------------------------
//  Of every part: what goes in at its terminals, what becomes heat, light and work, and what stays in its fields. A source
//  is what these do not explain. A coil or a capacitor gives back what it took: over a whole period it is no source.
void Live::Books::begin(const Engine& e) {
    const size_t n = static_cast<size_t>(e.count());
    in.assign(n, 0.0), out.assign(n, 0.0), held.resize(n), inNow.resize(n), outNow.resize(n), gives.resize(n, 0.0);
    air = seconds = 0.0;
    for (size_t k = 0; k < n; ++k) {
        const int i = static_cast<int>(k);
        held[k] = e.device(i).stored(e.local(i).data()), inNow[k] = e.watts(i), outNow[k] = e.device(i).heat();
    }
}
void Live::Books::add(const Engine& e) {
    const double h = e.lastStep();
    if (!(h > 0.0)) return;
    for (size_t k = 0; k < in.size(); ++k) {
        const double i = e.watts(static_cast<int>(k)), o = e.device(static_cast<int>(k)).heat();
        in[k] += 0.5 * h * (inNow[k] + i), out[k] += 0.5 * h * (outNow[k] + o);
        inNow[k] = i, outNow[k] = o;
    }
    air += h * e.airWatts(), seconds += h;
}
void Live::Books::end(const Engine& e, double window) {
    if (!(seconds > 0.0)) return;
    const double fade = std::exp(-seconds / window), w = (1.0 - fade) / seconds;
    double       u = 0.0, s = air;
    for (size_t k = 0; k < in.size(); ++k) {
        const int    i    = static_cast<int>(k);
        const double more = e.device(i).stored(e.local(i).data()) - held[k];
        s += more;
        if (source[k]) u += out[k];
        else u += in[k] - more;
        gives[k] = gives[k] * fade + (source[k] ? w * (out[k] + more - in[k]) : 0.0);
    }
    used = used * fade + w * u, kept = kept * fade + w * s, weight = weight * fade + 1.0 - fade;
}
double Live::seenAt(int device, int pin) const {
    const size_t k = static_cast<size_t>(device);
    return k + 1 < eye_.first.size() && static_cast<size_t>(eye_.first[k] + pin) < eye_.amps.size() ? eye_.amps[static_cast<size_t>(eye_.first[k] + pin)] : engine_->amps(device, pin);
}
double Live::seenLight(int part) const {
    const int k = deviceOf(part);
    if (k < 0) return 0.0;
    return !eye_.past && static_cast<size_t>(k) < eye_.light.size() ? eye_.light[static_cast<size_t>(k)] : device(part)->seen(kGlow);
}
double Live::seenColour(int part, int colour) const {
    const int k = deviceOf(part);
    if (k < 0) return 0.0;
    for (size_t i = 0; !eye_.past && i < eye_.mixers.size() && 3 * i < eye_.colours.size(); ++i)
        if (eye_.mixers[i] == k) return eye_.colours[3 * i + static_cast<size_t>(colour)];
    return device(part)->seen(static_cast<Seen>(kRed + colour));
}

// ---- Currents in the wires ---------------------------------------------------------------------------------------------------
//  A net has one voltage, but its wires carry different currents: what flows out of the pins spreads in them as in a web of
//  equal wire (each stretch's conductance is one over its length). Where there is only one way, this is Kirchhoff's law alone.
void Live::weave() {
    webs_.clear();
    flows_.assign(sheet_.wires.size(), 0.0);
    if (nets_.apart) return;
    webs_.resize(static_cast<size_t>(nets_.count) + 1);
    std::vector<std::map<Spot, int>> node(webs_.size());
    auto                             place = [&](int net, Spot s) {
        const auto [it, fresh] = node[static_cast<size_t>(net)].insert({s, webs_[static_cast<size_t>(net)].nodes});
        if (fresh) ++webs_[static_cast<size_t>(net)].nodes;
        return it->second;
    };
    for (size_t w = 0; w < sheet_.wires.size(); ++w) {
        const Wire& e   = sheet_.wires[w];
        const int   net = nets_.wires[w];
        const int   a = place(net, e.pts.front()), b = place(net, e.pts.back());
        webs_[static_cast<size_t>(net)].links.push_back({a, b, static_cast<int>(w), 1.0 / std::max(1, sheet_.length(e))});
    }
    std::map<int, int> hub;  // of each net: the place that its labels or grounds share
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const Part& p = sheet_.parts[i];
        for (size_t k = 0; k < p.kind().pins.size(); ++k) {
            const int net = nets_.pins[i][k], n = place(net, p.pin(static_cast<int>(k)));
            Web&      web = webs_[static_cast<size_t>(net)];
            if (device_[i] >= 0) web.taps.push_back({n, static_cast<int>(i), static_cast<int>(k)});
            if (p.is != Is::Ground && p.is != Is::Label) continue;
            const auto [it, first] = hub.insert({net, n});
            if (!first && it->second != n) web.links.push_back({n, it->second, -1, 1e3});
        }
    }
    for (Web& web : webs_) {
        const size_t n = static_cast<size_t>(web.nodes);
        if (web.links.empty()) continue;
        std::vector<double>& l = web.l;
        l.assign(n * n, 0.0);
        // (a small tie of every place to nowhere makes it solvable; as the currents add up to zero it carries next to nothing)
        for (size_t i = 0; i < n; ++i) l[i * n + i] = 1e-9;
        for (const Web::Link& k : web.links) {
            const size_t a = static_cast<size_t>(k.a), b = static_cast<size_t>(k.b);
            if (a == b) continue;
            l[a * n + a] += k.g, l[b * n + b] += k.g, l[a * n + b] -= k.g, l[b * n + a] -= k.g;
        }
        for (size_t i = 0; i < n; ++i)
            for (size_t j = 0; j <= i; ++j) {
                double s = l[i * n + j];
                for (size_t k = 0; k < j; ++k) s -= l[i * n + k] * l[j * n + k];
                l[i * n + j] = i == j ? std::sqrt(std::max(s, 1e-30)) : s / l[j * n + j];
            }
    }
}
void Live::measureWires(bool seen) {
    if (!engine_) return;
    if (nets_.apart) {
        flows_.resize(sheet_.wires.size());
        for (size_t w = 0; w < flows_.size(); ++w) flows_[w] = seen ? seenAt(wireDevice_[w], 0) : engine_->amps(wireDevice_[w], 0);
        return;
    }
    std::vector<double> x;
    for (const Web& web : webs_) {
        if (web.links.empty()) continue;
        const size_t n = static_cast<size_t>(web.nodes);
        x.assign(n, 0.0);
        for (const Web::Tap& t : web.taps) x[static_cast<size_t>(t.node)] -= seen ? seenAmps(t.part, t.pin) : amps(t.part, t.pin);
        for (size_t i = 0; i < n; ++i) {
            for (size_t k = 0; k < i; ++k) x[i] -= web.l[i * n + k] * x[k];
            x[i] /= web.l[i * n + i];
        }
        for (size_t i = n; i-- > 0;) {
            for (size_t k = i + 1; k < n; ++k) x[i] -= web.l[k * n + i] * x[k];
            x[i] /= web.l[i * n + i];
        }
        for (const Web::Link& k : web.links)
            if (k.wire >= 0) flows_[static_cast<size_t>(k.wire)] = (x[static_cast<size_t>(k.a)] - x[static_cast<size_t>(k.b)]) * k.g;
    }
}

}  // namespace ckt
