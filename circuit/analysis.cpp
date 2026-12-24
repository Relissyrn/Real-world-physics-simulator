// =============================================================================
//  circuit/analysis.cpp  -  frequency response, sweeps, noise, spectra
// =============================================================================
#include "analysis.hpp"
#include "devices.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

namespace ckt {

namespace {

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

// The same circuit once more, settled.
bool settled(const Sheet& s, Live& l, std::string& error) {
    Sheet t = s;
    t.setOption("settled", 1.0);
    l.window(t.option("window", 0.02));
    l.update(t);
    if (!l.engine() || l.engine()->count() == 0) return error = "There is nothing on the sheet to measure.", false;
    if (l.engine()->tooLarge()) return error = l.error(), false;
    if (!l.engine()->rest()) return error = "No operating point was found: the circuit does not settle.", false;
    return true;
}

std::vector<double> steps(double from, double to, bool log, int points) {
    std::vector<double> x(static_cast<size_t>(points));
    for (int i = 0; i < points; ++i) {
        const double u = points > 1 ? static_cast<double>(i) / (points - 1) : 0.0;
        x[static_cast<size_t>(i)] = log ? from * std::pow(to / from, u) : from + (to - from) * u;
    }
    return x;
}

std::vector<Curve> curvesFor(const std::vector<Channel>& channels) {
    std::vector<Curve> r;
    for (size_t i = 0; i < channels.size(); ++i)
        if (channels[i].part) r.push_back({static_cast<int>(i), channels[i].name, channels[i].unit, {}, {}});
    return r;
}

}  // namespace

int signalOf(const Sheet& s) {
    for (Is is : {Is::Sine, Is::Generator, Is::CurrentSource, Is::Supply, Is::Battery})
        for (const Part& p : s.parts)
            if (p.is == is) return p.id;
    return 0;
}

Chart bode(const Sheet& s, int source, double from, double to, int points) {
    Chart c;
    Live  l;
    if (!settled(s, l, c.error)) return c;
    const int id = source && s.part(source) >= 0 ? source : signalOf(s);
    if (!id) return c.error = "This needs a source that gives the signal: a generator, for example.", c;
    const int device = l.deviceOf(s.part(id));
    c.label  = "Frequency";
    c.curves = curvesFor(l.channels());
    c.curves.erase(std::remove_if(c.curves.begin(), c.curves.end(), [&](const Curve& k) { return l.channels()[static_cast<size_t>(k.place)].what == kTraceWatts; }), c.curves.end());
    if (c.curves.empty()) return c.error = "Nothing is on the scope: put a probe on a wire.", c;
    c.x = steps(from, to, true, points);
    const Engine&                     e = *l.engine();
    std::vector<std::complex<double>> x;
    std::vector<double>               before(c.curves.size(), 0.0);
    for (size_t n = 0; n < c.x.size(); ++n) {
        const double w = 2.0 * kPi * c.x[n];
        if (device < 0 || !l.engine()->response(device, w, x)) return c.error = "The source cannot give a signal here.", c;
        for (size_t k = 0; k < c.curves.size(); ++k) {
            const Channel&       h = l.channels()[static_cast<size_t>(c.curves[k].place)];
            const int            i = l.sheet().part(h.part);
            const Part&          p = l.sheet().parts[static_cast<size_t>(i)];
            const auto&          at = l.nets().pins[static_cast<size_t>(i)];
            std::complex<double> v = 0.0;
            int                  a = 0, b = 0;
            mainPins(p, a, b);
            if (h.what == kTraceVolts) {
                v = p.is == Is::Probe ? x[static_cast<size_t>(at[0])] : x[static_cast<size_t>(at[static_cast<size_t>(a)])] - x[static_cast<size_t>(at[static_cast<size_t>(b)])];
            } else {
                v = l.engine()->response(l.deviceOf(i), a, w, x);
                // (a terminal at ground has no equation: with two terminals the other one says it)
                if (e.net(l.deviceOf(i), a) == 0 && p.kind().pins.size() == 2) v = -l.engine()->response(l.deviceOf(i), b, w, x);
            }
            const double size = std::abs(v);
            c.curves[k].y.push_back(size > 1e-15 ? 20.0 * std::log10(size) : kNone);
            double turn = std::arg(v) * 180.0 / kPi;
            if (n > 0) turn += 360.0 * std::round((before[k] - turn) / 360.0);  // (goes on, instead of jumping from -180 to 180)
            before[k] = turn;
            c.curves[k].y2.push_back(size > 1e-15 ? turn : kNone);
        }
    }
    return c;
}

Chart sweep(const Sheet& s, int id, int field, double from, double to, bool log, int points) {
    Chart c;
    Live  l;
    Sheet t = s;
    int   i = id ? t.part(id) : -1;
    if (id && (i < 0 || field < 0 || field >= static_cast<int>(t.parts[static_cast<size_t>(i)].v.size()))) return c.error = "Pick a part whose value is to be turned.", c;
    c.log = log, c.unit = id ? t.parts[static_cast<size_t>(i)].kind().fields[static_cast<size_t>(field)].unit : kCelsius;
    c.label = id ? t.parts[static_cast<size_t>(i)].name + ", " + t.parts[static_cast<size_t>(i)].kind().fields[static_cast<size_t>(field)].label : "Temperature of the air";
    c.x     = steps(from, to, log, points);
    if (id) t.parts[static_cast<size_t>(i)].v[static_cast<size_t>(field)] = from;
    else t.setOption("celsius", from);
    if (!settled(t, l, c.error)) return c;
    c.curves = curvesFor(l.channels());
    if (c.curves.empty()) return c.error = "Nothing is on the scope: put a probe on a wire, or show the current of a part.", c;
    Engine& e    = *l.engine();
    bool    none = true;
    for (double value : c.x) {
        bool ok = true;
        if (id) {
            Part& p = t.parts[static_cast<size_t>(i)];
            p.v[static_cast<size_t>(field)] = value;
            Device& d = e.device(l.deviceOf(i));
            if (d.fits(p)) d.set(p), e.refresh();
            else ok = false;
        } else {
            for (int k = 0; k < e.count(); ++k) {
                Device& d = e.device(k);
                d.ambient = value;
                if (d.part > 0) d.set(t.parts[static_cast<size_t>(t.part(d.part))]);
            }
            e.refresh();
        }
        ok   = ok && e.rest();
        none = none && !ok;
        for (Curve& k : c.curves) k.y.push_back(ok ? l.channelNow(k.place) : kNone);
        if (!ok) e.start(0.0);  // (tries again from nothing at the next value)
    }
    if (none) c.error = "No operating point was found: the circuit does not settle.";
    return c;
}

Chart noise(const Sheet& s, int id, double from, double to, int points, double& total, std::vector<Share>& shares) {
    Chart c;
    Live  l;
    total = 0.0;
    shares.clear();
    if (!settled(s, l, c.error)) return c;
    c.label = "Frequency";
    int    a = -1, b = 0;
    double most = -1.0;
    for (size_t k = 0; k < l.channels().size(); ++k) {
        const Channel& h = l.channels()[k];
        if (!h.part || h.what != kTraceVolts) continue;
        const int   i  = l.sheet().part(h.part);
        const Part& p  = l.sheet().parts[static_cast<size_t>(i)];
        const auto& at = l.nets().pins[static_cast<size_t>(i)];
        int         pa = 0, pb = 0;
        mainPins(p, pa, pb);
        const int na = at[static_cast<size_t>(p.is == Is::Probe ? 0 : pa)], nb = p.is == Is::Probe ? 0 : at[static_cast<size_t>(pb)];
        double    sum = 0.0;
        for (double f : steps(from, to, true, 5)) {  // a taste of it
            double density = 0.0;
            if (l.engine()->noise(na, nb, 2.0 * kPi * f, density, nullptr)) sum += density;
        }
        if (h.part == id) sum = kNever;
        if (sum <= most) continue;
        most = sum, a = na, b = nb;
        c.curves = {{static_cast<int>(k), h.name, kPerRootHertz, {}, {}}};
    }
    if (a < 0) return c.error = "No voltage is on the scope: put a probe where the noise is to be measured.", c;
    c.x = steps(from, to, true, points);
    std::vector<double> part(static_cast<size_t>(l.engine()->count()), 0.0), now;
    double              before = 0.0;
    for (size_t n = 0; n < c.x.size(); ++n) {
        double density = 0.0;
        if (!l.engine()->noise(a, b, 2.0 * kPi * c.x[n], density, &now)) return c.error = "The circuit does not settle.", c;
        c.curves[0].y.push_back(std::sqrt(density));
        const double band = n > 0 ? c.x[n] - c.x[n - 1] : 0.0;
        total += 0.5 * (density + before) * band;
        for (size_t k = 0; k < now.size(); ++k) part[k] += now[k] * (n > 0 ? band : 0.0);
        before = density;
    }
    double sum = 0.0;
    for (double v : part) sum += v;
    for (size_t k = 0; k < part.size(); ++k)
        if (sum > 0.0 && part[k] > 0.0 && l.engine()->device(static_cast<int>(k)).part > 0) shares.push_back({l.engine()->device(static_cast<int>(k)).part, part[k] / sum});
    std::stable_sort(shares.begin(), shares.end(), [](const Share& p, const Share& q) { return p.part2 > q.part2; });
    total = std::sqrt(total);
    return c;
}

// ---- Spectra ---------------------------------------------------------------------------------------------------------
namespace {

// The fast Fourier transform in place; the length is a power of two.
void fourier(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double                      angle = -2.0 * kPi / static_cast<double>(len);
        std::vector<std::complex<double>> turn(len / 2);
        for (size_t k = 0; k < len / 2; ++k) turn[k] = std::polar(1.0, angle * static_cast<double>(k));
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<double> u = a[i + k], v = a[i + k + len / 2] * turn[k];
                a[i + k] = u + v, a[i + k + len / 2] = u - v;
            }
    }
}

}  // namespace

Chart spectrum(const Record& r, const std::vector<Channel>& channels, double t0, double t1) {
    Chart c;
    c.label  = "Frequency";
    c.log    = false;
    c.curves = curvesFor(channels);
    constexpr size_t kPoints = 4096;
    t0 = std::max(t0, r.from()), t1 = std::min(t1, r.to());
    if (c.curves.empty()) return c.error = "Nothing is on the scope: put a probe on a wire.", c;
    if (!(t1 > t0) || r.count() < 8) return c.error = "There is nothing recorded yet.", c;
    const double dt = (t1 - t0) / static_cast<double>(kPoints);
    for (size_t k = 0; k < kPoints / 2; ++k) c.x.push_back(static_cast<double>(k) / (t1 - t0));
    for (Curve& curve : c.curves) {
        // Each sample is the mean over its stretch of time: nothing faster folds back into the picture.
        const int           p = curve.place;
        std::vector<double> sum(kPoints, 0.0), time(kPoints, 0.0);
        for (size_t i = r.find(t0); i < r.count() && r[i].t0 < t1; ++i) {
            const Record::Bin& b = r[i];
            if (!std::isfinite(b.first[p]) || !std::isfinite(b.last[p]) || b.t1 <= b.t0) continue;
            const double a0 = std::max(b.t0, t0), a1 = std::min(b.t1, t1);
            for (size_t n = std::min(kPoints - 1, static_cast<size_t>((a0 - t0) / dt)); n < kPoints; ++n) {
                const double s0 = std::max(a0, t0 + static_cast<double>(n) * dt), s1 = std::min(a1, t0 + static_cast<double>(n + 1) * dt);
                if (s1 <= s0) {
                    if (s0 >= a1) break;
                    continue;
                }
                // (a long bin is one step: a straight line; of a short one the mean is known)
                const double mid = (0.5 * (s0 + s1) - b.t0) / (b.t1 - b.t0);
                const double v = b.t1 - b.t0 > dt ? b.first[p] + mid * (b.last[p] - b.first[p]) : b.area[p] / (b.t1 - b.t0);
                sum[n] += v * (s1 - s0), time[n] += s1 - s0;
            }
        }
        std::vector<std::complex<double>> a(kPoints);
        double                            mean = 0.0;
        for (size_t n = 0; n < kPoints; ++n) sum[n] = time[n] > 0.0 ? sum[n] / time[n] : 0.0, mean += sum[n] / static_cast<double>(kPoints);
        for (size_t n = 0; n < kPoints; ++n) a[n] = (sum[n] - mean) * (0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(n) / static_cast<double>(kPoints)));
        fourier(a);
        for (size_t k = 0; k < kPoints / 2; ++k) {
            const double x = kPi * static_cast<double>(k) / static_cast<double>(kPoints), smooth = k ? std::sin(x) / x : 1.0;  // what the mean over a stretch has taken away
            curve.y.push_back(k ? std::abs(a[k]) * 4.0 / static_cast<double>(kPoints) / smooth : std::fabs(mean));
        }
        curve.y[1] = 0.0;  // (of the constant part, which the window spreads)
    }
    return c;
}

bool strongest(const Chart& c, size_t curve, double& hertz, double& amplitude, double& distortion) {
    if (curve >= c.curves.size() || c.x.size() < 16) return false;
    const std::vector<double>& y = c.curves[curve].y;
    size_t                     top = 2;
    for (size_t k = 2; k + 2 < y.size(); ++k)
        if (y[k] > y[top]) top = k;
    if (!(y[top] > 1e-12)) return false;
    // The peak lies between two points; with this window the energy of the five around it is exact.
    auto strength = [&](double at) {
        const size_t k = static_cast<size_t>(std::lround(at));
        double       e = 0.0;
        for (size_t j = k < 2 ? 0 : k - 2; j <= k + 2 && j < y.size(); ++j) e += j ? y[j] * y[j] : 0.0;
        return std::sqrt(e / 1.5);
    };
    double weight = 0.0, place = 0.0;
    for (size_t j = top < 2 ? 1 : top - 2; j <= top + 2 && j < y.size(); ++j) weight += y[j] * y[j], place += static_cast<double>(j) * y[j] * y[j];
    place /= weight;
    amplitude = strength(place);
    double sum = 0.0;
    for (int n = 2; n * place + 3.0 < static_cast<double>(y.size()) && n < 40; ++n) {
        const double s = strength(n * place);
        sum += s * s;
    }
    hertz      = place * (c.x[1] - c.x[0]);
    distortion = std::sqrt(sum) / amplitude;
    return true;
}

}  // namespace ckt
