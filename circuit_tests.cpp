// =============================================================================
//  circuit_tests.cpp  -  checks the circuit lab (circuit/) against closed forms,
//                        data sheets and the laws of electricity
// =============================================================================
//  Build:  build.bat        (or: g++ -std=c++17 -O2 -I. circuit_tests.cpp circuit/*.cpp -o circuit_tests.exe)
//  Run:    circuit_tests.exe        (some seconds, on all processors; exit code 0 = all checks passed)
// =============================================================================
#include "circuit/analysis.hpp"
#include "circuit/curves.hpp"
#include "circuit/examples.hpp"
#include "circuit/field.hpp"
#include "circuit/minds.hpp"
#include "circuit/models.hpp"
#include "circuit/network.hpp"
#include "circuit/network_chore.hpp"
#include "circuit/network_curves.hpp"
#include "circuit/review.hpp"
#include "circuit_tests_programs.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace ckt {
struct SheetChecks {  // (a friend of Sheet)
    // Moves a group. True if afterwards those pins are connected that should be, and no others. contact: something was put on
    // top of something else, found here by comparing every place with every other.
    static bool move(Sheet& s, const std::set<int>& ids, int dx, int dy, bool& contact) {
        const Nets           before = s.nets();
        const std::set<Spot> go     = s.moving(ids);
        std::map<Spot, Spot> now;
        for (const Spot& p : go) now[p] = {p.x + dx, p.y + dy};
        Sheet         t = s;  // as it stands before any wire is led anew
        std::set<int> whole;
        for (Part& p : t.parts)
            if (ids.count(p.id)) p.at.x += dx, p.at.y += dy;
        std::vector<std::pair<Spot, int>> places;  // with their nets
        for (size_t i = 0; i < t.parts.size(); ++i)
            for (size_t k = 0; k < before.pins[i].size(); ++k) places.push_back({t.parts[i].pin(static_cast<int>(k)), before.pins[i][k]});
        std::vector<size_t> stay;
        for (size_t w = 0; w < t.wires.size(); ++w) {
            std::vector<Spot>& p = t.wires[w].pts;
            const bool         a = go.count(p.front()) != 0, b = go.count(p.back()) != 0;
            for (const Spot& q : {p.front(), p.back()}) places.push_back({go.count(q) ? now[q] : q, before.wires[w]});
            if (!a && !b) stay.push_back(w);
            if (!a || !b) continue;
            whole.insert(t.wires[w].id);
            for (Spot& q : p) q.x += dx, q.y += dy;
        }
        contact = false;
        for (const auto& p : places) {
            for (const auto& q : places) contact = contact || (p.first == q.first && p.second != q.second);
            for (size_t w : stay)
                for (size_t i = 0; i + 1 < t.wires[w].pts.size(); ++i) {
                    const Spot a = t.wires[w].pts[i], b = t.wires[w].pts[i + 1], c = p.first;
                    contact = contact || (p.second != before.wires[w] && (c.x - a.x) * (c.x - b.x) <= 0 && (c.y - a.y) * (c.y - b.y) <= 0);
                }
        }
        const std::vector<int> wanted = t.meant(now, whole, before);
        s.move(ids, dx, dy);
        return contact == (wanted != Sheet::grouping(before)) && Sheet::grouping(s.nets()) == wanted;
    }
};
}  // namespace ckt
using namespace ckt;

namespace {

// The checks do not depend on each other and run at the same time, each on a thread of its own: what they have to say
// is printed in order at the end. (Each thread has only a pointer of its own, not a string: see hardware_tests.cpp.)
std::atomic<int>          gFailures{0};
constexpr double          kPatience = 900.0;  // s of real time that a simulation may take: no result depends on how fast this computer is
thread_local std::string* tReport = nullptr;

void result(bool ok, const char* name, const std::string& detail) {
    *tReport += std::string("  [") + (ok ? "PASS" : "FAIL") + "] " + name + '\n';
    if (!detail.empty()) *tReport += "         " + detail + '\n';
    if (!ok) ++gFailures;
}

template <class... A>
std::string say(const char* format, A... a) {
    char b[600];
    std::snprintf(b, sizeof b, format, a...);
    return b;
}

using Values = std::vector<std::pair<const char*, double>>;

// A circuit made of nets by number; 0 is ground.
struct Rig {
    Engine            e;
    int               nets = 0;
    std::vector<Part> parts;
    double            ambient = 25.0;

    int add(const Part& p, const std::vector<int>& at) {
        for (int n : at) nets = std::max(nets, n);
        std::unique_ptr<Device> d = makeDevice(p);
        d->part = static_cast<int>(parts.size()), d->ambient = ambient;
        d->set(p);
        parts.push_back(p);
        return e.add(std::move(d), at);
    }
    static Part make(Is is, const Values& v, const char* model = nullptr) {
        Part p = makePart(is);
        if (model && !applyModel(p, model)) result(false, "A model is missing", model);
        for (const auto& [key, value] : v)
            if (!p.put(key, value)) result(false, "A value is missing", key);
        return p;
    }
    int part(Is is, const Values& v, const std::vector<int>& at) { return add(make(is, v), at); }
    int model(Is is, const char* name, const std::vector<int>& at, const Values& v = {}) { return add(make(is, v, name), at); }
    int resistor(double ohms, int a, int b) { return part(Is::Resistor, {{"ohms", ohms}, {"watts", 1e6}}, {a, b}); }
    int capacitor(double farads, int a, int b, double start = 0.0) { return part(Is::Capacitor, {{"farads", farads}, {"volts", 1e6}, {"start", start}, {"esr", 1e-5}, {"holds", 1e12}}, {a, b}); }
    int coil(double henries, int a, int b, double ohms = 1e-6) { return part(Is::Inductor, {{"henries", henries}, {"ohms", ohms}, {"core", 0.0}}, {a, b}); }
    int volts(double u, int plus, int minus = 0) { return part(Is::Supply, {{"volts", u}, {"amps", 1e4}, {"ohms", 1e-6}}, {plus, minus}); }

    // A computer: its GPIOs by number; its first ground pin is joined to 'ground', its 5 V and 3.3 V pins to nets if they are not 0.
    int board(Is is, const std::string& program, const std::map<int, int>& gpio, int ground = 0, int five = 0, int three = 0, const Values& v = {}) {
        Part p = make(is, v);
        p.text = program;
        const Board&      b = boardOf(is);
        std::vector<int>  at(b.pins.size(), 0);
        std::vector<char> used(b.pins.size(), 0);
        auto              join = [&](int pin, int net) { at[static_cast<size_t>(pin)] = net, used[static_cast<size_t>(pin)] = 1, nets = std::max(nets, net); };
        for (const auto& [g, net] : gpio) join(b.pinOf(g), net);
        bool done[3] = {ground < 0, five == 0, three == 0};
        for (size_t i = 0; i < b.pins.size(); ++i) {
            const Foot f = b.pins[i].foot;
            const int  k = f == Foot::Ground ? 0 : f == Foot::Five ? 1 : f == Foot::Three ? 2 : -1;
            if (k < 0 || done[k]) continue;
            join(static_cast<int>(i), k == 0 ? ground : k == 1 ? five : three);
            done[k] = true;
        }
        std::unique_ptr<Device> d = makeDevice(p);
        Computer*               c = computerOf(d.get());
        c->wired(used);
        parts.push_back(p);
        const int k = e.add(std::move(d), at);
        e.addAgent(c, k);
        return k;
    }
    Computer& pc(int k) { return *computerOf(&e.device(k)); }

    void build(double longest = 1e-3) {
        e.accuracy.longest = longest;
        e.build(nets);
        e.start(0.0);
    }
    bool rest() {
        e.build(nets);
        e.start(0.0);
        return e.rest();
    }
    template <class F>
    bool run(double until, F each) {
        while (e.time() < until) {
            if (!e.step(until)) return false;
            each();
        }
        return true;
    }
    bool   run(double until) { return run(until, [] {}); }
    double v(int net) const { return e.volts(net); }
    double i(int device, int pin = 0) const { return e.amps(device, pin); }
    double power() const {  // what all parts together take in: nothing (Tellegen)
        double sum = e.airWatts();
        for (int k = 0; k < e.count(); ++k) sum += e.watts(k);
        return sum;
    }
};

double off(double is, double should) { return std::fabs(is - should) / std::max(1e-300, std::fabs(should)); }

// The time at which a voltage passes a level, from the steps.
struct Edge {
    double t0 = 0.0, v0 = 0.0;
    bool   first = true;
    std::vector<double> up, down;
    void   see(double t, double v, double level) {
        if (!first && v0 <= level && v > level) up.push_back(t0 + (t - t0) * (level - v0) / (v - v0));
        if (!first && v0 >= level && v < level) down.push_back(t0 + (t - t0) * (level - v0) / (v - v0));
        t0 = t, v0 = v, first = false;
    }
};

// ---- The mathematics ----------------------------------------------------------------------------------------------------------
// The engine's own e^x, ln(1 + e^x) and tanh, of which diodes and transistors are made, against those of the compiler.
void testCurves() {
    std::mt19937_64 g(11);
    double          worst[5] = {};
    const auto      off      = [&](int k, double mine, double exact) {
        const double by = std::fabs(mine - exact) / std::max(std::fabs(exact), 1e-300);
        worst[k]        = std::max(worst[k], by == by ? by : 1.0);
    };
    for (const double most : {1e-6, 0.4, 3.0, 40.0, 690.0}) {
        std::uniform_real_distribution<double> u(-most, most);
        for (int k = 0; k < 40000; ++k) {
            const double x = u(g);
            double       slope = 0.0;
            off(0, quickExp(x), std::exp(x));
            off(1, bend(x, slope), x > 40.0 ? x : std::log1p(std::exp(x)));
            off(2, slope, 1.0 / (1.0 + std::exp(-x)));
            off(3, level(x, slope), std::tanh(x));
            if (std::fabs(x) < 3.0) off(4, slope, 1.0 / (std::cosh(x) * std::cosh(x)));  // (further out it is 1 - 0.99...: the engine needs it as exact as tanh, not as itself)
        }
    }
    double     slope = 0.0;
    const bool ends  = quickExp(-800.0) == 0.0 && quickExp(0.0) == 1.0 && quickExp(-0.0) == 1.0 && std::isinf(quickExp(1e9)) && std::isnan(quickExp(std::nan(""))) && level(1e9, slope) == 1.0 && level(-1e9, slope) == -1.0 &&
                       bend(-1e9, slope) == 0.0 && bend(1e9, slope) == 1e9;
    const double most = *std::max_element(worst, worst + 5);
    result(ends && most < 4e-14 && worst[0] < 1e-15 && worst[1] < 2e-15 && worst[3] < 3e-15, "The curves of diodes and transistors", say("e^x within %.1e of itself, ln(1 + e^x) %.1e (slope %.1e), tanh %.1e (slope %.1e), in 200000 places%s", worst[0], worst[1], worst[2], worst[3], worst[4], ends ? "" : "; wrong at the ends"));
}

void testMatrix() {
    std::mt19937 rng(5);
    auto         random = [&] { return std::uniform_real_distribution<double>(-1.0, 1.0)(rng); };
    double       worst = 0.0, worstTurned = 0.0;
    for (int round = 0; round < 30; ++round) {
        const int                        n = 5 + round * 4;
        std::vector<std::vector<double>> a(static_cast<size_t>(n + 1), std::vector<double>(static_cast<size_t>(n + 1), 0.0));
        Lu<double>                       lu;
        lu.clear(n);
        std::vector<std::pair<int, int>> places;
        for (int i = 1; i <= n; ++i) {
            // (some rows have nothing on the diagonal, as those of voltage sources)
            for (int k = 0; k < 4; ++k) places.push_back({i, 1 + static_cast<int>((rng() % static_cast<unsigned>(n)))});
            places.push_back({i, i % n + 1});
        }
        std::vector<double> values;
        for (const auto& [i, j] : places) {
            const size_t s = static_cast<size_t>(lu.slot(i, j));
            if (values.size() <= s) values.resize(s + 1, 0.0);
            const double x = random() + (j == i % n + 1 ? 3.0 : 0.0);
            values[s] += x, a[static_cast<size_t>(i)][static_cast<size_t>(j)] += x;
        }
        values.resize(static_cast<size_t>(lu.slots()), 0.0);
        std::vector<double> want(static_cast<size_t>(n + 1)), rhs(static_cast<size_t>(n + 1), 0.0), turned(static_cast<size_t>(n + 1), 0.0);
        for (int i = 1; i <= n; ++i) want[static_cast<size_t>(i)] = random();
        for (size_t i = 1; i <= static_cast<size_t>(n); ++i)
            for (size_t j = 1; j <= static_cast<size_t>(n); ++j) rhs[i] += a[i][j] * want[j], turned[i] += a[j][i] * want[j];
        if (!lu.factor(values)) worst = 1.0;
        lu.solve(rhs), lu.solveTurned(turned);
        for (size_t i = 1; i <= static_cast<size_t>(n); ++i) worst = std::max(worst, std::fabs(rhs[i] - want[i])), worstTurned = std::max(worstTurned, std::fabs(turned[i] - want[i]));
    }
    result(worst < 1e-9 && worstTurned < 1e-9, "Sparse equations are solved exactly", say("up to 121 unknowns: worst error %.1g, of the transposed ones %.1g", worst, worstTurned));
}

void testResistors() {
    // Twelve equal resistors on the edges of a cube: 5/6 of one of them from corner to opposite corner.
    Rig r;
    r.volts(5.0, 7);
    for (int a = 0; a < 8; ++a)
        for (int bit : {1, 2, 4})
            if (!(a & bit)) r.resistor(1000.0, a, a | bit);
    const bool   ok   = r.rest();
    const double cube = 5.0 / -r.i(0);
    // A ladder without an end of 1 ohm resistors: the golden ratio.
    Rig l;
    l.volts(1.0, 1);
    for (int k = 1; k <= 30; ++k) l.resistor(1.0, k, k + 1), l.resistor(1.0, k + 1, 0);
    l.rest();
    const double golden = 1.0 / -l.i(0);
    result(ok && off(cube, 2500.0 / 3.0) < 1e-6 && std::fabs(golden - 1.6180339887) < 1e-5, "Ohm and Kirchhoff: a cube and an endless ladder of resistors",
           say("cube of 1 k\xCE\xA9: %.4f \xCE\xA9 (5/6 k\xCE\xA9); ladder of 1 \xCE\xA9: %.7f \xCE\xA9 (golden ratio)", cube, golden));
}

void testCharging() {
    std::string said;
    double      errors[3] = {};
    for (int k = 0; k < 3; ++k) {
        Rig r;
        r.volts(5.0, 1), r.resistor(1000.0, 1, 2), r.capacitor(1e-6, 2, 0);
        r.e.accuracy.relative = k == 0 ? 1e-3 : k == 1 ? 1e-4 : 1e-5;
        r.build(1e-3);
        r.run(5e-3, [&] { errors[k] = std::max(errors[k], std::fabs(r.v(2) - 5.0 * (1.0 - std::exp(-r.e.time() / 1e-3)))); });
        said += say("%s%.1g V in %lld steps", k ? ", " : "", errors[k], r.e.steps());
    }
    result(errors[0] < 6e-3 && errors[1] < 1.5e-3 && errors[2] < 4e-4, "A capacitor charges as 1 - e^(-t/RC), and better when told so", "worst error of 5 V: " + said);
}

void testRinging() {
    const double R = 10.0, L = 1e-3, C = 1e-6, U = 5.0, a = R / (2.0 * L), w = std::sqrt(1.0 / (L * C) - a * a);
    Rig          r;
    const int    u = r.volts(U, 1), res = r.resistor(R, 1, 2), coil = r.coil(L, 2, 3), cap = r.capacitor(C, 3, 0);
    r.build(2e-5);
    double worst = 0.0, work = 0.0, heat = 0.0, t0 = 0.0, p0 = 0.0, h0 = 0.0;
    r.run(1.5e-3, [&] {
        const double t = r.e.time();
        worst = std::max(worst, std::fabs(r.v(3) - U * (1.0 - std::exp(-a * t) * (std::cos(w * t) + a / w * std::sin(w * t)))));
        const double p = -r.e.watts(u), h = r.e.watts(res);
        work += 0.5 * (p + p0) * (t - t0), heat += 0.5 * (h + h0) * (t - t0), t0 = t, p0 = p, h0 = h;
    });
    const double stored = r.e.device(coil).stored(r.e.local(coil).data()) + r.e.device(cap).stored(r.e.local(cap).data());
    // Without a resistor it swings on.
    Rig q;
    q.coil(L, 1, 0), q.capacitor(C, 1, 0, 5.0);
    q.build(2e-5);
    double most = 0.0;
    q.run(49.0 * 2.0 * kPi * std::sqrt(L * C));
    q.run(50.0 * 2.0 * kPi * std::sqrt(L * C), [&] { most = std::max(most, std::fabs(q.v(1))); });
    result(worst < 0.02 && off(heat + stored, work) < 2e-3 && most > 4.75 && most < 5.02, "A coil, a capacitor and a resistor ring down as the formula says",
           say("worst error %.2g V of 5 V; %.4g \xC2\xB5J went in, %.4g became heat, %.4g are stored; without a resistor 5 V are still %.3f V after 50 swings", worst, 1e6 * work, 1e6 * heat, 1e6 * stored, most));
}

void testSineAndResponse() {
    // At its corner frequency an RC low-pass lets 0.7071 through, 45 degrees late: in time, and by the small-signal analysis.
    const double R = 1000.0, C = 1e-7, f = 1.0 / (2.0 * kPi * R * C);
    Rig          r;
    const int    s = r.part(Is::Sine, {{"volts", 1.0}, {"hertz", f}, {"ohms", 1e-6}}, {1, 0});
    r.resistor(R, 1, 2), r.capacitor(C, 2, 0);
    r.build(1e-5);
    double a = 0.0, b = 0.0, t0 = 9.0 / f, prev = 9.0 / f, va = 0.0, vb = 0.0;
    r.run(t0);
    va = r.v(2) * std::sin(2.0 * kPi * f * t0), vb = r.v(2) * std::cos(2.0 * kPi * f * t0);
    r.run(10.0 / f, [&] {  // Fourier's integrals over one period
        const double t = r.e.time(), x = r.v(2) * std::sin(2.0 * kPi * f * t), y = r.v(2) * std::cos(2.0 * kPi * f * t);
        a += 0.5 * (x + va) * (t - prev), b += 0.5 * (y + vb) * (t - prev), prev = t, va = x, vb = y;
    });
    a *= 2.0 * f, b *= 2.0 * f;
    const double                      size = std::hypot(a, b), phase = std::atan2(b, a) * 180.0 / kPi;
    std::vector<std::complex<double>> x;
    r.e.response(s, 2.0 * kPi * f, x);
    const double gain = std::abs(x[2] / x[1]), late = std::arg(x[2] / x[1]) * 180.0 / kPi;
    result(std::fabs(size - std::sqrt(0.5)) < 2e-3 && std::fabs(phase + 45.0) < 0.3 && std::fabs(gain - std::sqrt(0.5)) < 1e-6 && std::fabs(late + 45.0) < 1e-4,
           "An RC filter at its corner: 0.7071 and -45\xC2\xB0", say("in time %.4f and %.2f\xC2\xB0, by the response %.6f and %.4f\xC2\xB0", size, phase, gain, late));

    // A resonant circuit over four decades against its formula.
    Rig q;
    const double L = 1e-3, Cq = 1e-8, Rq = 20.0;
    const int    src = q.part(Is::Sine, {{"volts", 1.0}, {"hertz", 1000.0}, {"ohms", 1e-6}}, {1, 0});
    q.coil(L, 1, 2, 1e-6), q.capacitor(Cq, 2, 3), q.resistor(Rq, 3, 0);
    q.rest();
    double worst = 0.0;
    for (double lf = 2.0; lf < 7.0; lf += 0.05) {
        const double w = 2.0 * kPi * std::pow(10.0, lf);
        q.e.response(src, w, x);
        const std::complex<double> z(Rq + 2e-6 + 1e-5, w * L - 1.0 / (w * Cq)), want = Rq / z;
        worst = std::max(worst, std::abs(x[3] - want) / std::abs(want));
    }
    result(worst < 1e-3, "The response of a resonant circuit from 100 Hz to 10 MHz", say("worst deviation from R / (R + j\xCF\x89L + 1/j\xCF\x89" "C): %.1g", worst));
}

void testNoise() {
    // Johnson and Nyquist: 4kTR; and whatever the resistor is, a capacitor holds kT/C of it.
    std::string said;
    bool        ok = true;
    for (double R : {1e3, 1e6}) {
        const double C = 1e-9;
        Rig          r;
        r.volts(0.0, 1), r.resistor(R, 1, 2), r.capacitor(C, 2, 0);
        r.rest();
        double low, sum = 0.0, last = 0.0, lf0 = 0.0;
        r.e.noise(2, 0, 1e-3 / (R * C), low);
        bool first = true;
        for (double lf = -4.0; lf <= 5.0; lf += 0.01) {
            const double w = std::pow(10.0, lf) / (R * C);
            double       d;
            r.e.noise(2, 0, w, d);
            if (!first) sum += 0.5 * (d + last) * (w - lf0) / (2.0 * kPi);
            last = d, lf0 = w, first = false;
        }
        const double T = 298.15, all = std::sqrt(sum), want = std::sqrt(kBoltzmann * T / C);
        ok = ok && off(low, 4.0 * kBoltzmann * T * R) < 1e-3 && off(all, want) < 5e-3;
        said += say("%s%.0f k\xCE\xA9: %.2f nV/\xE2\x88\x9AHz, together %.3f \xC2\xB5V (%.3f)", said.empty() ? "" : "; ", R / 1e3, 1e9 * std::sqrt(low), 1e6 * all, 1e6 * want);
    }
    result(ok, "Thermal noise: 4kTR, and kT/C on a capacitor", said);
}

// ---- Fields -----------------------------------------------------------------------------------------------------------------------
void testCoils() {
    // Nagaoka's table: diameter over length, and his coefficient.
    const double table[][2] = {{0.1, 0.9588}, {0.5, 0.8181}, {1.0, 0.6884}, {2.0, 0.5255}, {5.0, 0.3198}, {10.0, 0.2033}};
    double       worst = 0.0;
    for (const auto& row : table) {
        const double r = 0.01, l = 2.0 * r / row[0], k = coilInductance(100.0, r, l) / (kMu0 * kPi * r * r * 1e4 / l);
        worst = std::max(worst, std::fabs(k - row[1]));
    }
    // Maxwell's formula for two circles against Neumann's double integral.
    double       far = 0.0;
    const double cases[][3] = {{0.05, 0.05, 0.02}, {0.03, 0.06, 0.01}, {0.02, 0.1, 0.2}};
    for (const auto& c : cases) {
        double    sum = 0.0;
        const int n   = 4000;  // (the integrand depends only on the difference of the angles)
        for (int i = 0; i < n; ++i) {
            const double phi = 2.0 * kPi * (i + 0.5) / n;
            sum += std::cos(phi) / std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2] - 2.0 * c[0] * c[1] * std::cos(phi));
        }
        const double neumann = kMu0 / (4.0 * kPi) * c[0] * c[1] * 2.0 * kPi * sum * 2.0 * kPi / n;
        far = std::max(far, off(circlesMutual(c[0], c[1], c[2]), neumann));
    }
    result(worst < 1e-4 && far < 1e-9, "Coils from their shape: Nagaoka's table, Neumann's integral", say("coefficient within %.1g of the table, mutual inductance within %.1g of the integral", worst, far));

    // The field in the middle of a square of wire: 2 sqrt(2) mu0 I / (pi a).
    const double a = 0.1, h = 0.05, b = segmentField(-h, -h, h, -h, 0, 0, 1e-4) + segmentField(h, -h, h, h, 0, 0, 1e-4) + segmentField(h, h, -h, h, 0, 0, 1e-4) + segmentField(-h, h, -h, -h, 0, 0, 1e-4);
    const double want = 2.0 * std::sqrt(2.0) * kMu0 / (kPi * a);
    // The skin effect: a thick wire at 1 MHz carries its current in a ring; at low frequencies there is mu0/8pi inside.
    const double r = 1e-3, rho = 1.724e-8, w = 2.0 * kPi * 1e6, depth = std::sqrt(2.0 * rho / (w * kMu0)), ring = rho / (kPi * (2.0 * r - depth) * depth);
    const double ac = wireImpedance(w, r, rho).real(), inside = wireImpedance(100.0, r, rho).imag() / 100.0, dc = wireImpedance(1.0, r, rho).real();
    result(off(b, want) < 1e-9 && off(ac, ring) < 0.02 && off(inside, kMu0 / (8.0 * kPi)) < 1e-3 && off(dc, rho / (kPi * r * r)) < 1e-6, "Biot-Savart, and the skin effect",
           say("square of 10 cm, 1 A: %.4f \xC2\xB5T (%.4f); 2 mm of copper at 1 MHz: %.1f m\xCE\xA9/m instead of %.1f", 1e6 * b, 1e6 * want, 1e3 * ac, 1e3 * dc));
}

void testLines() {
    // 10 m of cable at 66 % of the speed of light; the far end ends in three different ways.
    std::string  said;
    bool         ok = true;
    const double time = 10.0 / (0.66 * kLight);
    for (double load : {50.0, 1e9, 1e-3, 150.0}) {
        Rig r;
        r.part(Is::Generator, {{"shape", 4}, {"low", 0.0}, {"high", 2.0}, {"hertz", 1e3}, {"duty", 50.0}, {"delay", 1e-8}, {"rise", 0.0}, {"ohms", 50.0}}, {1, 0});
        const int line = r.part(Is::Line, {{"metres", 10.0}, {"ohms", 50.0}, {"speed", 66.0}, {"loss", 0.0}}, {1, 0, 2, 0});
        (void)line;
        r.resistor(load, 2, 0);
        r.build(1e-9);
        Edge   there, back;
        double early = 0.0, late = 0.0;
        const double gamma = (load - 50.0) / (load + 50.0);
        r.run(1e-8 + 3.0 * time, [&] {
            const double t = r.e.time() - 1e-8;
            there.see(t, r.v(2), 0.5 * (1.0 + gamma));
            back.see(t, gamma >= 0.0 ? r.v(1) : -r.v(1), gamma >= 0.0 ? 1.0 + 0.5 * gamma : -1.0 - 0.5 * gamma);
            if (t > 0.5 * time && t < 1.9 * time) early = r.v(1);
            late = r.v(1);
        });
        const double arrives = there.up.empty() ? 0.0 : there.up[0];
        ok = ok && std::fabs(early - 1.0) < 1e-3 && std::fabs(late - (1.0 + gamma)) < 2e-3 && std::fabs(r.v(2) - (1.0 + gamma)) < 2e-3 && (load < 1.0 || std::fabs(arrives - time) < 2e-10);
        ok = ok && (std::fabs(gamma) < 0.01 || (!back.up.empty() && std::fabs(back.up.back() - 2.0 * time) < 3e-10));
        said += say("%s%.3g \xCE\xA9: %.3f V", said.empty() ? "" : ", ", load, late);
    }
    // A quarter of a wave long, it turns 100 ohms into Z\xC2\xB2/R = 25 ohms.
    Rig q;
    const int s = q.part(Is::Sine, {{"volts", 1.0}, {"hertz", 1e6}, {"ohms", 1e-6}}, {1, 0});
    q.part(Is::Line, {{"metres", 10.0}, {"ohms", 50.0}, {"speed", 66.0}, {"loss", 0.0}}, {1, 0, 2, 0}), q.resistor(100.0, 2, 0);
    q.rest();
    std::vector<std::complex<double>> x;
    q.e.response(s, 2.0 * kPi / (4.0 * time), x);
    const double z = 1.0 / std::abs(x[static_cast<size_t>(q.nets + 1)]);
    result(ok && std::fabs(z - 25.0) < 0.01, "Waves on a cable: they need their time, and come back from a wrong end", say("arrives after %.2f ns; at the start then ", 1e9 * time) + said + say("; quarter wave: %.3f \xCE\xA9", z));

    // What arrives is what set out, and so is the picture of it, which has straight lines from step to step: with every corner of
    // edges that rise and fall within less than a step.
    double       bent  = 0.0;
    size_t       steps = 0;
    const double way = 2.0 * time, pace = 5e-9;
    for (double rise : {2e-9, 4e-9, 1.3e-8}) {
        Rig p;
        p.part(Is::Generator, {{"shape", 4}, {"low", 0.0}, {"high", 10.0}, {"hertz", 5e6}, {"duty", 20.0}, {"rise", rise}, {"ohms", 50.0}}, {1, 0});
        p.part(Is::Line, {{"metres", 20.0}, {"ohms", 50.0}, {"speed", 66.0}, {"loss", 0.0}}, {1, 0, 2, 0}), p.resistor(50.0, 2, 0);
        p.build(pace);
        std::vector<std::array<double, 3>> seen;
        p.run(way + 4e-7, [&] { seen.push_back({p.e.time(), p.v(1), p.v(2)}); });
        const auto at = [&seen](double t, size_t k) {
            const size_t n = static_cast<size_t>(std::lower_bound(seen.begin() + 1, seen.end() - 1, t, [](const std::array<double, 3>& a, double b) { return a[0] < b; }) - seen.begin());
            const auto  &a = seen[n - 1], &b = seen[n];
            return a[k] + (b[k] - a[k]) * (t - a[0]) / (b[0] - a[0]);
        };
        for (double t = way + 1e-9; t < way + 4e-7; t += 1e-10) bent = std::max(bent, std::fabs(at(t, 2) - at(t - way, 1)));
        steps = std::max(steps, seen.size());
    }
    result(bent < 0.02 && steps < 800, "A pulse arrives with the corners of its edges",
           say("5 V, edges of 2 to 13 ns, steps of %.0f ns: what arrives is what set out within %.1f mV, in %d steps at most", 1e9 * pace, 1e3 * bent, static_cast<int>(steps)));
}

void testPlatesAndWires() {
    Rig r;
    r.part(Is::Plates, {{"area", 100.0}, {"gap", 1e-3}, {"er", 1.0}}, {1, 0});
    const double c = r.e.device(0).seen(kCapacitance);
    // Charged through a megohm from 5 kV, it sparks at 3 kV, again and again.
    Rig s;
    s.volts(5000.0, 1), s.resistor(1e6, 1, 2), s.part(Is::Plates, {{"area", 100.0}, {"gap", 1e-3}, {"er", 1.0}}, {2, 0});
    s.build(1e-6);
    double most = 0.0;
    Edge   falls;
    s.run(5e-4, [&] { most = std::max(most, s.v(2)), falls.see(s.e.time(), s.v(2), 1500.0); });
    const double period = falls.down.size() > 2 ? falls.down[2] - falls.down[1] : 0.0, want = 1e6 * c * std::log((5000.0 - 60.0) / 2000.0);
    result(off(c, 8.8541878128e-11) < 1e-9 && std::fabs(most - 3000.0) < 60.0 && off(period, want) < 0.06, "Two plates: \xCE\xB5" "0 A/d, and a spark at 3 kV/mm",
           say("%.3f pF; sparks at %.0f V every %.1f \xC2\xB5s (%.1f)", 1e12 * c, most, 1e6 * period, 1e6 * want));
}

// ---- Semiconductors ------------------------------------------------------------------------------------------------------------------
void testDiodes() {
    // Shockley's law with a resistor, solved here by halving.
    Rig       r;
    const int d = r.model(Is::Diode, "1N4148", {2, 0});
    r.volts(5.0, 1), r.resistor(1000.0, 1, 2);
    r.rest();
    const Part& p = r.parts[0];
    double      lo = 0.0, hi = 1.0;
    for (int k = 0; k < 100; ++k) {
        const double u = 0.5 * (lo + hi), i = p.get("is") * (std::exp(u / (p.get("n") * thermalVolts(25.0))) - 1.0);
        (u + i * (1000.0 + p.get("rs")) > 5.0 ? hi : lo) = u;
    }
    const double i = (5.0 - lo) / (1000.0 + p.get("rs"));
    result(off(r.i(d), i) < 1e-6 && std::fabs(r.v(2) - 0.62) < 0.1, "A diode obeys Shockley's law", say("5 V over 1 k\xCE\xA9: %.6f mA (%.6f), %.4f V", 1e3 * r.i(d), 1e3 * i, r.v(2)));

    // Warmer: 2 mV less for each degree. An LED and a Zener diode have the voltages that they are sold with.
    double u[2];
    for (int k = 0; k < 2; ++k) {
        Rig w;
        w.ambient = k ? 75.0 : 25.0;
        w.model(Is::Diode, "1N4148", {1, 0}), w.part(Is::CurrentSource, {{"amps", 1e-3}}, {1, 0});
        w.rest();
        u[k] = w.v(1);
    }
    const double slope = 1e3 * (u[1] - u[0]) / 50.0;
    double       worst = 0.0;
    for (const Model& m : kindOf(Is::Led).models) {
        Rig  w;
        Part q = Rig::make(Is::Led, {}, m.name);
        w.add(q, {1, 0}), w.part(Is::CurrentSource, {{"amps", q.get("amps")}}, {1, 0});
        w.rest();
        worst = std::max(worst, std::fabs(w.v(1) - q.get("volts")));
    }
    // The makers' coefficients, from the coldest to the hottest air. (A blue crystal needs e^75 times its smallest current at -40 degrees.)
    const double falls[] = {1.9, 1.9, 2.0, 2.0, 3.0, 3.0, 1.2};
    double       strays  = 0.0;
    for (const Model& m : kindOf(Is::Led).models)
        for (double celsius : {-40.0, -10.0, 10.0, 85.0}) {
            Rig        w;
            const Part q = Rig::make(Is::Led, {}, m.name);
            w.ambient    = celsius;
            w.add(q, {1, 0}), w.part(Is::CurrentSource, {{"amps", q.get("amps")}}, {1, 0});
            w.rest();
            strays = std::max(strays, std::fabs(1e3 * (w.v(1) - q.get("volts")) / (celsius - 25.0) + falls[static_cast<size_t>(q.get("colour"))]));
        }
    for (const Model& m : kindOf(Is::Zener).models) {
        double v[2];
        Part   q = Rig::make(Is::Zener, {}, m.name);
        for (int k = 0; k < 2; ++k) {
            Rig w;
            w.add(q, {0, 1}), w.part(Is::CurrentSource, {{"amps", q.get("at") * (k ? 1.01 : 1.0)}}, {1, 0});
            w.rest();
            v[k] = w.v(1);
        }
        worst = std::max({worst, std::fabs(v[0] - q.get("volts")), 0.1 * off((v[1] - v[0]) / (0.01 * q.get("at")), q.get("ohms"))});
    }
    result(slope < -1.4 && slope > -2.6 && worst < 0.02 && strays < 0.05, "Its voltage falls with the temperature; LEDs and Zener diodes keep theirs",
           say("%.2f mV/K; worst deviation of a named one %.3f V; LEDs from -40 to 85 \xC2\xB0" "C: within %.2f mV/K of their sheets", slope, worst, strays));
}

void testRectifier() {
    // Four 1N4007, 12 V at 50 Hz, 1000 uF, 100 mA: the ripple is about I / (2 f C).
    Rig r;
    r.part(Is::Sine, {{"volts", 17.0}, {"hertz", 50.0}, {"ohms", 0.5}}, {1, 2});
    for (const auto& n : {std::pair<int, int>{1, 3}, {2, 3}, {0, 1}, {0, 2}}) r.model(Is::Diode, "1N4007", {n.first, n.second});
    r.part(Is::Electrolytic, {{"farads", 1e-3}, {"volts", 25.0}, {"esr", 0.05}, {"holds", 1000.0}}, {3, 0});
    r.resistor(150.0, 3, 0);
    r.build(2e-4);
    double least = 1e9, most = 0.0, residual = 0.0, power = 0.0;
    const bool ran = r.run(0.2) && r.run(0.24, [&] {
        least = std::min(least, r.v(3)), most = std::max(most, r.v(3));
        residual = std::max(residual, r.e.residual()), power = std::max(power, std::fabs(r.power()));
    });
    const double ripple = most - least, about = most / 150.0 / (100.0 * 1e-3);
    result(ran && ripple > 0.65 * about && ripple < about && most > 15.0 && most < 16.0 && residual < 1e-8 && power < 1e-6, "A bridge rectifier with its ripple",
           say("%.2f V with %.2f V of ripple (at most I/2fC = %.2f); currents add up to %.1g A, powers to %.1g W", most, ripple, about, residual, power));
}

void testTransistors() {
    // 60 mV for each decade of the collector's current; the gain of the data sheet; saturation.
    std::string said;
    bool        ok = true;
    struct Row {
        Is          is;
        const char* name;
        double      ic, vce, least, most;  // hFE there, by the data sheets
    };
    for (const Row& row : {Row{Is::Npn, "2N3904", 10e-3, 1.0, 100, 300}, {Is::Pnp, "2N3906", 10e-3, 1.0, 100, 300}, {Is::Npn, "BC547B", 2e-3, 5.0, 200, 450}, {Is::Pnp, "BC557B", 2e-3, 5.0, 200, 475},
                           {Is::Npn, "2N2222A", 150e-3, 10.0, 100, 300}, {Is::Npn, "BD139", 150e-3, 2.0, 40, 250}, {Is::Pnp, "BD140", 150e-3, 2.0, 40, 250}, {Is::Npn, "TIP31C", 1.0, 4.0, 25, 130}, {Is::Pnp, "TIP32C", 1.0, 4.0, 25, 130}}) {
        const double s = row.is == Is::Pnp ? -1.0 : 1.0;
        double       lo = 1e-9, hi = 1.0, beta = 0.0;
        for (int k = 0; k < 40; ++k) {  // which base current gives this collector current?
            const double ib = std::sqrt(lo * hi);
            Rig          r;
            const int    q = r.model(row.is, row.name, {1, 2, 0}, {{"rise", 1e-3}});
            r.volts(s * row.vce, 1), r.part(Is::CurrentSource, {{"amps", s * ib}}, {2, 0});
            r.rest();
            const double ic = s * r.i(q, 0);
            (ic > row.ic ? hi : lo) = ib, beta = ic / ib;
        }
        if (beta < row.least || beta > row.most) ok = false, said += say("%s: gain %.0f, not %.0f to %.0f; ", row.name, beta, row.least, row.most);
        else said += say("%s %.0f, ", row.name, beta);
    }
    double u[2];
    for (int k = 0; k < 2; ++k) {
        double lo = 0.3, hi = 0.8;
        for (int n = 0; n < 40; ++n) {
            Rig       r;
            const int q = r.model(Is::Npn, "2N3904", {1, 2, 0});
            r.volts(5.0, 1), r.volts(0.5 * (lo + hi), 2);
            r.rest();
            (r.i(q, 0) > (k ? 1e-4 : 1e-5) ? hi : lo) = 0.5 * (lo + hi);
        }
        u[k] = lo;
    }
    Rig       sat;
    const int qs = sat.model(Is::Npn, "2N3904", {1, 2, 0});
    sat.part(Is::CurrentSource, {{"amps", 10e-3}}, {1, 0}), sat.part(Is::CurrentSource, {{"amps", 1e-3}}, {2, 0});
    sat.rest();
    (void)qs;
    const double decade = 1e3 * (u[1] - u[0]);
    result(ok && std::fabs(decade - 59.2) < 1.0 && sat.v(1) < 0.2 && sat.v(1) > 0.02 && sat.v(2) > 0.65 && sat.v(2) < 0.85, "Transistors have the gain of their data sheets, and 59 mV per decade",
           "gain " + said + say("%.1f mV; saturated at 10 mA: %.3f V", decade, sat.v(1)));

    // A pair of them shares a current as tanh(U / 2 UT); and an amplifier's gain is gm R.
    double worst = 0.0;
    for (double ud : {-0.06, -0.02, 0.0, 0.01, 0.03, 0.08}) {
        Rig       r;
        const int a = r.model(Is::Npn, "BC547B", {1, 2, 3}, {{"rise", 1e-3}}), b = r.model(Is::Npn, "BC547B", {1, 0, 3}, {{"rise", 1e-3}});
        r.volts(5.0, 1), r.volts(ud, 2), r.volts(-10.0, 4), r.part(Is::CurrentSource, {{"amps", 1e-4}}, {4, 3});
        r.rest();
        const double share = (r.i(a, 0) - r.i(b, 0)) / (r.i(a, 0) + r.i(b, 0));
        worst = std::max(worst, std::fabs(share - std::tanh(ud / (2.0 * thermalVolts(25.0)))));
    }
    Rig       amp;
    const int src = amp.part(Is::Sine, {{"volts", 1e-3}, {"hertz", 1e3}, {"offset", 0.62}, {"ohms", 1e-3}}, {2, 0}), q = amp.model(Is::Npn, "2N3904", {3, 2, 0});
    amp.volts(10.0, 1), amp.resistor(4700.0, 1, 3);
    amp.rest();
    std::vector<std::complex<double>> x;
    amp.e.response(src, 2.0 * kPi * 1000.0, x);
    const double ic = amp.i(q, 0), gm = ic / thermalVolts(25.0), ro = (74.03 + amp.v(3) - 0.62) / ic, want = gm * (4700.0 * ro / (4700.0 + ro)), gain = std::abs(x[3] / x[2]);
    result(worst < 3e-3 && off(gain, want) < 0.04, "A differential pair follows tanh, an amplifier gm R", say("worst deviation %.1g; gain %.1f at %.2f mA (gm R = %.1f)", worst, gain, 1e3 * ic, want));
}

void testMosfets() {
    struct Row {
        const char* name;
        Is          is;
        double      vgs, id, ohms;  // the data sheet's on-resistance: typical or, where it gives only that, the largest
        bool        most;
    };
    std::string said;
    bool        ok = true;
    for (const Row& row : {Row{"IRLZ44N", Is::Nmos, 5.0, 25.0, 0.025, true}, {"2N7000", Is::Nmos, 4.5, 0.075, 5.3, true}, {"AO3400A", Is::Nmos, 4.5, 5.0, 0.032, true}, {"IRF540N", Is::Nmos, 10.0, 16.0, 0.044, true},
                           {"AO3401A", Is::Pmos, 4.5, 3.5, 0.064, true}, {"IRF9540N", Is::Pmos, 10.0, 11.0, 0.117, true}}) {
        const double s = row.is == Is::Pmos ? -1.0 : 1.0;
        Rig          r;
        r.model(row.is, row.name, {1, 2, 0}, {{"rise", 1e-3}});
        r.part(Is::CurrentSource, {{"amps", s * row.id}}, {1, 0}), r.volts(s * row.vgs, 2);
        r.rest();
        const double on = s * r.v(1) / row.id;
        ok = ok && on < row.ohms && on > 0.3 * row.ohms;
        said += say("%s%s %.3g \xCE\xA9", said.empty() ? "" : ", ", row.name, on);
    }
    // The square law above the threshold, and an exponential one below it.
    auto drain = [](double vgs) {
        Rig       r;
        const int q = r.add(Rig::make(Is::Nmos, {{"threshold", 2.0}, {"gain", 0.1}, {"ohms", 1e-3}, {"lambda", 0.0}, {"rise", 1e-3}}), {1, 2, 0});
        r.volts(10.0, 1), r.volts(vgs, 2);
        r.rest();
        return r.i(q, 0);
    };
    const double square = drain(5.0) / (0.5 * 0.1 * 9.0), decade = 100.0 / std::log10(drain(1.8) / drain(1.7));
    result(ok && std::fabs(square - 1.0) < 0.01 && std::fabs(decade - 59.2) < 2.0, "MOSFETs have the on-resistance of their data sheets, and follow the square law",
           said + say("; \xC2\xBD k (U - Ut)\xC2\xB2 within %.2f %%, below it %.1f mV per decade", 100.0 * std::fabs(square - 1.0), decade));
}

// ---- Chips -----------------------------------------------------------------------------------------------------------------------------
void testOpAmps() {
    // Ten times, turned round: at rest, and up to its bandwidth / 11.
    Rig       r;
    const int s = r.part(Is::Sine, {{"volts", 0.1}, {"hertz", 1e3}, {"offset", 0.1}, {"ohms", 1e-6}}, {1, 0});
    r.resistor(1e4, 1, 2), r.resistor(1e5, 2, 3);
    r.model(Is::OpAmp, "TL072", {0, 2, 3, 4, 5}, {{"offset", 0.0}});
    r.volts(12.0, 4), r.volts(-12.0, 5);
    r.rest();
    const double                      dc = r.v(3) / r.v(1), bw = r.parts[3].get("gbw") / 11.0;
    std::vector<std::complex<double>> x;
    r.e.response(s, 2.0 * kPi * bw, x);
    const double corner = std::abs(x[3] / x[1]);
    // A follower that is given a jump of 5 V goes there at its slew rate; an amplifier stops short of its supply.
    Rig f;
    f.part(Is::Generator, {{"shape", 4}, {"low", 0.0}, {"high", 5.0}, {"hertz", 1e3}, {"duty", 50.0}, {"delay", 1e-6}, {"rise", 0.0}, {"ohms", 1.0}}, {1, 0});
    f.model(Is::OpAmp, "LM358", {1, 2, 2, 3, 0}, {{"offset", 0.0}});
    f.volts(12.0, 3);
    f.build(1e-6);
    Edge a, b;
    f.run(3e-5, [&] { a.see(f.e.time(), f.v(2), 1.0), b.see(f.e.time(), f.v(2), 4.0); });
    const double slew = a.up.empty() || b.up.empty() ? 0.0 : 3.0 / (b.up[0] - a.up[0]);
    Rig          o;
    o.volts(1.0, 1), o.volts(9.0, 3), o.resistor(1e3, 4, 0), o.resistor(9e4, 4, 2), o.model(Is::OpAmp, "LM358", {1, 4, 2, 3, 0}), o.resistor(1e4, 2, 0);
    o.rest();
    result(std::fabs(dc + 10.0) < 2e-3 && std::fabs(corner - 10.0 / std::sqrt(2.0)) < 0.15 && off(slew, f.parts[1].get("slew")) < 0.03 && std::fabs(o.v(2) - 7.5) < 0.15, "Op-amps: gain, bandwidth, slew rate, and the end of their range",
           say("gain %.4f; at %.0f kHz still %.2f; %.2f V/\xC2\xB5s; at 9 V it ends at %.2f V", dc, bw / 1e3, corner, 1e-6 * slew, o.v(2)));
}

void testTimerAndLogic() {
    // The 555 as an oscillator: 1.4427 / ((R1 + 2 R2) C).
    Rig r;
    r.volts(5.0, 1);
    r.resistor(1e4, 1, 2), r.resistor(4.7e4, 2, 3), r.capacitor(1e-8, 3, 0), r.capacitor(1e-8, 5, 0);
    r.model(Is::Timer, "TLC555", {0, 3, 4, 1, 5, 3, 2, 1});
    r.build(2e-5);
    Edge out;
    r.run(1.2e-2, [&] { out.see(r.e.time(), r.v(4), 2.5); });
    const size_t n      = out.up.size();  // (the first ones differ: the capacitor at CTRL has to charge)
    const double period = n > 9 ? (out.up[n - 1] - out.up[n - 6]) / 5.0 : 0.0, want = (1e4 + 2.0 * 4.7e4) * 1e-8 * std::log(2.0);
    result(off(period, want) < 0.01, "A 555 blinks at ln 2 (R1 + 2 R2) C", say("%.4f ms (%.4f)", 1e3 * period, 1e3 * want));

    // Truth tables; a ring of three inverters; a flip-flop halves a frequency.
    bool ok = true;
    for (const auto& row : {std::pair<Is, int>{Is::And, 8}, {Is::Or, 14}, {Is::Nand, 7}, {Is::Nor, 1}, {Is::Xor, 6}})
        for (int in = 0; in < 4; ++in) {
            Rig g;
            g.volts(in & 1 ? 5.0 : 0.0, 1), g.volts(in & 2 ? 5.0 : 0.0, 2), g.part(row.first, {}, {1, 2, 3});
            g.rest();
            ok = ok && (g.v(3) > 2.5) == ((row.second >> in & 1) != 0);
        }
    Rig ring;
    for (int k = 0; k < 3; ++k) ring.part(Is::Not, {{"delay", 0.8e-8 + 0.2e-8 * k}, {"farads", 1e-13}}, {k + 1, (k + 1) % 3 + 1});
    ring.build(1e-9);
    Edge swing;
    ring.run(1e-6, [&] { swing.see(ring.e.time(), ring.v(1), 2.5); });
    const double t = swing.up.size() > 4 ? (swing.up.back() - swing.up[1]) / static_cast<double>(swing.up.size() - 2) : 0.0;
    Rig          half;
    half.part(Is::Generator, {{"shape", 0}, {"hertz", 1e6}, {"low", 0.0}, {"high", 5.0}}, {1, 0}), half.part(Is::FlipFlop, {}, {3, 1, 2, 3, 4, 4}), half.volts(5.0, 4);
    half.build(2e-8);
    Edge d;
    half.run(2.05e-5, [&] { d.see(half.e.time(), half.v(2), 2.5); });
    result(ok && std::fabs(t - 6e-8) < 2e-9 && d.up.size() == 11, "Logic: truth tables, a ring of inverters, a flip-flop that halves", say("ring %.2f ns for twice 8 + 10 + 12 ns; %d edges out of 21", 1e9 * t, static_cast<int>(d.up.size())));

    // A comparator with feedback switches at two levels.
    Rig c;
    c.part(Is::Generator, {{"shape", 1}, {"low", 0.0}, {"high", 5.0}, {"hertz", 100.0}, {"duty", 50.0}, {"ohms", 1.0}}, {1, 0});
    c.volts(5.0, 5), c.part(Is::Comparator, {{"offset", 0.0}, {"bias", 0.0}}, {3, 1, 2, 5, 0});
    c.resistor(1e3, 5, 2), c.resistor(1e4, 5, 3), c.resistor(1e4, 3, 0), c.resistor(1e5, 2, 3);
    c.build(2e-5);
    double up = 0.0, down = 0.0;
    bool   was = true;
    c.run(2e-2, [&] {
        const bool now = c.v(2) > 2.5;
        if (now != was) (now ? down : up) = c.v(1);
        was = now;
    });
    // The levels by superposition: the output is near 5 V (through 1 k) or near 0.
    const double g = 2e-4 + 1.0 / 1.01e5, hi = (5.0 * 1e-4 + 5.0 / 1.01e5) / g, lo = 5.0 * 1e-4 / (2e-4 + 1e-5);
    result(std::fabs(up - hi) < 0.02 && std::fabs(down - lo) < 0.02, "A comparator with hysteresis switches at two levels", say("up at %.3f V (%.3f), down at %.3f V (%.3f)", up, hi, down, lo));
}

void testPower() {
    // 7805: 5 V out of 9 V; with 5.5 V in front it cannot; 1 A from 12 V without a heat sink is too hot for it.
    Rig r;
    r.volts(9.0, 1), r.model(Is::Regulator, "7805", {1, 0, 2}), r.resistor(10.0, 2, 0);
    r.rest();
    Rig low;
    low.volts(5.5, 1), low.model(Is::Regulator, "7805", {1, 0, 2}), low.resistor(10.0, 2, 0);
    low.rest();
    Rig hot;
    hot.volts(12.0, 1);
    const int u = hot.model(Is::Regulator, "7805", {1, 0, 2});
    hot.resistor(5.0, 2, 0);
    hot.build(0.02);
    // With nothing at its output it holds its voltage too; a load that wants more than it can give pulls it down to a diode below 0.
    double alone[2];
    for (int k = 0; k < 2; ++k) {
        Rig a;
        a.volts(9.0, 1), a.model(Is::Regulator, "7805", {1, 0, 2}, {{"rise", 1e-3}}), a.part(Is::CurrentSource, {{"amps", k ? 3.0 : 0.0}}, {0, 2});
        alone[k] = a.rest() ? a.v(2) : 99.0;
    }
    double most = 0.0, least = 9.0;
    hot.run(20.0, [&] { most = std::max(most, hot.e.device(u).celsius()), least = std::min(least, hot.v(2) + (hot.e.time() < 1.0 ? 9.0 : 0.0)); });
    result(std::fabs(r.v(2) - 5.0) < 0.05 && low.v(2) < 4.6 && low.v(2) > 3.0 && std::fabs(alone[0] - 5.0) < 0.01 && alone[1] < -0.3 && alone[1] > -1.5 && most > 160.0 && most < 170.0 && least < 1.0 && !hot.e.device(u).fault.empty(), "A regulator holds 5 V, needs its headroom, and protects itself",
           say("%.3f V; without a load %.3f V; from 5.5 V only %.2f V; without a heat sink it goes off at %.0f \xC2\xB0" "C", r.v(2), alone[0], low.v(2), most));
}

// ---- Things that move, glow and break -----------------------------------------------------------------------------------------------------
void testMotors() {
    const Part   p = Rig::make(Is::Motor, {});
    const double U = p.get("volts"), R = U / p.get("stall"), w0 = p.get("rpm") * 2.0 * kPi / 60.0, k = (U - p.get("idle") * R) / w0, J = p.get("inertia") * 1e-7;
    Rig          r;
    r.volts(U, 1);
    const int m = r.add(p, {1, 0});
    r.build(1e-3);
    double peak = 0.0, at63 = 0.0, work = 0.0, heat = 0.0, t0 = 0.0;
    r.run(1.0, [&] {
        const double t = r.e.time(), w = r.e.unknown(m, 1);
        peak = std::max(peak, r.i(m));
        if (at63 == 0.0 && w > (1.0 - std::exp(-1.0)) * w0) at63 = t;
        work += r.e.watts(m) * (t - t0), heat += r.e.device(m).heat() * (t - t0), t0 = t;
    });
    const double rpm = r.e.device(m).seen(kSpeedRpm), stored = r.e.device(m).stored(r.e.local(m).data()), tau = J * R / (k * k);
    // Loaded: the speed falls in a straight line with the torque.
    Rig l;
    l.volts(U, 1);
    const int n = l.part(Is::Motor, {{"load", 3.0}}, {1, 0});
    l.build(1e-3);
    l.run(2.0);
    const double want = (U - (p.get("idle") + 3e-3 / k) * R) / k * 60.0 / (2.0 * kPi), loaded = l.e.device(n).seen(kSpeedRpm);
    result(off(rpm, p.get("rpm")) < 1e-3 && peak < p.get("stall") && peak > 0.8 * p.get("stall") && off(at63, tau) < 0.12 && off(loaded, want) < 2e-3 && off(heat + stored, work) < 0.02, "A motor: speed, stall current, run-up and load",
           say("%.0f rpm (%.0f), %.2f A at the start, %.0f ms (J R / k\xC2\xB2 = %.0f), %.0f rpm at 3 mN m (%.0f)", rpm, p.get("rpm"), peak, 1e3 * at63, 1e3 * tau, loaded, want));

    // Through a bridge: forwards, backwards, let go.
    double speeds[3];
    for (int way = 0; way < 3; ++way) {
        Rig b;
        b.volts(way == 0 ? 3.3 : 0.0, 1), b.volts(way == 1 ? 3.3 : 0.0, 2), b.volts(6.0, 3), b.volts(3.3, 6);
        b.model(Is::Bridge, "DRV8833", {1, 2, 6, 4, 5, 3, 0});
        const int d = b.part(Is::Motor, {}, {4, 5});
        b.build(1e-3);
        b.run(0.8);
        speeds[way] = b.e.device(d).seen(kSpeedRpm);
    }
    result(speeds[0] > 8500.0 && std::fabs(speeds[0] + speeds[1]) < 1.0 && std::fabs(speeds[2]) < 1.0, "A motor driver turns it both ways", say("%.0f, %.0f, %.0f rpm", speeds[0], speeds[1], speeds[2]));
}

void testRelayLampFuse() {
    // A relay pulls when its coil's current has grown to 70 %: -L/R ln(1 - 0.7), and its armature needs its time.
    Rig r;
    r.volts(5.0, 1);
    const Part p = Rig::make(Is::Relay, {});
    r.add(p, {1, 0, 2, 3, 4}), r.volts(9.0, 2), r.resistor(100.0, 3, 0), r.resistor(100.0, 4, 0);
    r.build(1e-4);
    Edge on, offs;
    r.run(0.05, [&] { on.see(r.e.time(), r.v(3), 4.5), offs.see(r.e.time(), r.v(4), 4.5); });
    const double pull = -p.get("henries") / p.get("ohms") * std::log(1.0 - 0.7), closes = on.up.empty() ? 0.0 : on.up[0], leaves = offs.down.empty() ? 0.0 : offs.down[0];
    result(std::fabs(leaves - pull) < 2e-4 && std::fabs(closes - pull - p.get("delay")) < 3e-4, "A relay pulls when its coil's current has grown", say("leaves after %.2f ms (%.2f), closes after %.2f ms", 1e3 * leaves, 1e3 * pull, 1e3 * closes));

    Rig       l;
    const int lamp = l.part(Is::Lamp, {}, {1, 0});
    l.volts(12.0, 1);
    l.build(1e-3);
    double most = 0.0;
    l.run(2.0, [&] { most = std::max(most, l.i(lamp)); });
    const double steady = l.i(lamp) * 12.0, hot = l.e.unknown(lamp, 0);
    Rig          f;
    const int    fuse = f.part(Is::Fuse, {{"amps", 1.0}, {"speed", 0.1}}, {1, 2});
    f.volts(5.0, 1), f.resistor(5.0 / 3.0 - 0.08, 2, 0);
    f.build(1e-4);
    double melted = 0.0;
    f.run(1.0, [&] { if (melted == 0.0 && f.e.device(fuse).burnt) melted = f.e.time(); });
    const double want = -0.1 * std::log(1.0 - 1.45 * 1.45 / 9.0);
    result(std::fabs(steady - 5.0) < 0.05 && std::fabs(hot - 2700.0) < 10.0 && most / l.i(lamp) > 10.0 && off(melted, want) < 0.02, "A lamp draws many times its current when it is cold; a fuse melts in its time",
           say("lamp: %.2f A at first, %.3f A hot (%.0f K); fuse for 1 A at 3 A: %.1f ms (%.1f)", most, l.i(lamp), hot, 1e3 * melted, 1e3 * want));
}

void testTransformers() {
    // 10 : 1 with 8 ohms behind it looks like 800 ohms.
    Rig       r;
    const int s = r.part(Is::Sine, {{"volts", 100.0}, {"hertz", 1e3}, {"ohms", 1e-3}}, {1, 0});
    r.part(Is::Transformer, {{"ratio", 10.0}, {"henries", 100.0}, {"k", 1.0}, {"ohms1", 0.0}, {"ohms2", 0.0}}, {1, 0, 2, 0}), r.resistor(8.0, 2, 0);
    r.rest();
    std::vector<std::complex<double>> x;
    r.e.response(s, 2.0 * kPi * 1e3, x);
    const double ratio = std::abs(x[1] / x[2]), z = std::abs(x[1]) / std::abs(x[3]);
    // A saturated core lets the current shoot up.
    double peaks[2];
    for (int k = 0; k < 2; ++k) {
        Rig t;
        t.part(Is::Sine, {{"volts", 325.0}, {"hertz", 50.0}, {"phase", 90.0}, {"ohms", 1.0}}, {1, 0});
        const int c = t.part(Is::Transformer, {{"ratio", 20.0}, {"henries", 10.0}, {"k", 0.998}, {"ohms1", 20.0}, {"ohms2", 0.1}, {"sat", k ? 0.05 : 0.0}}, {1, 0, 2, 0});
        t.resistor(1e4, 2, 0);
        t.build(2e-4);
        peaks[k] = 0.0;
        // (after the first moment, in which the capacitance of the winding is charged)
        t.run(0.1, [&] { peaks[k] = std::max(peaks[k], t.e.time() > 1e-5 ? std::fabs(t.i(c)) : 0.0); });
    }
    // Two coils in the air, tuned to the same frequency: power crosses the gap.
    const Part   pair = Rig::make(Is::CoilPair, {});
    Rig          w;
    const int    d = w.add(pair, {1, 0, 2, 0});
    const double k = w.e.device(d).seen(kCoupling), l1 = w.e.device(d).seen(kInductance);
    const double m = coilsMutual(20.0, 0.025, 20.0 * 5e-4, 20.0, 0.025, 20.0 * 5e-4, 0.02);
    result(std::fabs(ratio - 10.0) < 1e-3 && off(z, 800.0) < 2e-3 && peaks[1] > 3.0 * peaks[0] && off(k * l1, m) < 1e-6, "Transformers: voltages, resistances, a full core, and coils in the air",
           say("%.4f : 1, 8 \xCE\xA9 seen as %.1f \xCE\xA9; magnetising current %.0f mA, with a full core %.0f mA; coils 2 cm apart: k = %.3f", ratio, z, 1e3 * peaks[0], 1e3 * peaks[1], k));
}

void testBatteryAndHeat() {
    // A battery gives what it holds; a resistor gets as hot as its power makes it, and burns when that is too much.
    Rig       r;
    const int b = r.model(Is::Battery, "AA cell, alkaline", {1, 0}, {{"amphours", 0.01}});
    r.resistor(10.0, 1, 0);
    r.build(0.05);
    double out = 0.0, t0 = 0.0;
    r.run(100.0, [&] { out -= r.i(b) * (r.e.time() - t0), t0 = r.e.time(); });
    const double left = r.e.device(b).seen(kCharge);
    Rig          h;
    h.volts(5.0, 1);
    const int warm = h.part(Is::Resistor, {{"ohms", 100.0}, {"watts", 0.25}, {"tempco", 0.0}}, {1, 0}), bad = h.part(Is::Resistor, {{"ohms", 10.0}, {"watts", 0.25}, {"tempco", 0.0}}, {1, 0});
    h.build(0.02);
    double died = 0.0;
    h.run(120.0, [&] { if (died == 0.0 && h.e.device(bad).burnt) died = h.e.time(); });
    result(off(out, (1.0 - left) * 36.0) < 1e-3 && std::fabs(h.e.device(warm).celsius() - 25.0 - 85.0) < 1.0 && died > 0.2 && died < 30.0, "A battery runs down; resistors warm up, and burn out when it is too much",
           say("%.2f C drawn, %.1f %% left; at its rated power %.0f \xC2\xB0" "C; 2.5 W in 0.25 W: burnt after %.1f s", out, 100.0 * left, h.e.device(warm).celsius(), died));
}

void testSpeakerAndCrystal() {
    // A loudspeaker's impedance peaks at its cone's resonance, by (Bl)²/damping; a crystal is sharp.
    const Part p = Rig::make(Is::Speaker, {});
    Rig        r;
    const int  s = r.part(Is::Sine, {{"volts", 1.0}, {"hertz", 1e3}, {"ohms", 1e-6}}, {1, 0});
    r.add(p, {1, 0});
    r.rest();
    std::vector<std::complex<double>> x;
    r.e.response(s, 2.0 * kPi * p.get("hertz"), x);
    const double peak = 1.0 / std::abs(x[2]), damp = p.get("grams") * 1e-3 * 2.0 * kPi * p.get("hertz") / p.get("q"), want = p.get("ohms") + p.get("bl") * p.get("bl") / damp;
    Rig          c;
    const int    g = c.part(Is::Sine, {{"volts", 1.0}, {"hertz", 1e3}, {"ohms", 1e-6}}, {1, 0});
    c.model(Is::Crystal, "32.768 kHz watch crystal", {1, 2}), c.resistor(1e4, 2, 0);
    c.rest();
    double best = 0.0, at = 0.0;
    for (double f = 32760.0; f < 32776.0; f += 0.05) {
        c.e.response(g, 2.0 * kPi * f, x);
        if (std::abs(x[2]) > best) best = std::abs(x[2]), at = f;
    }
    c.e.response(g, 2.0 * kPi * (at + 20.0), x);
    result(off(peak, want) < 0.01 && std::fabs(at - 32768.0) < 0.2 && best > 5.0 * std::abs(x[2]), "A loudspeaker's resonance and a crystal's", say("%.1f \xCE\xA9 at %.0f Hz (%.1f); the crystal passes %.2f Hz", peak, p.get("hertz"), want, at));
}

// ---- Programs ---------------------------------------------------------------------------------------------------------------------------
// Pins that are not there: only what the program does counts.
struct NoPins : PinHost {
    double t1 = 0.0;
    std::vector<std::pair<double, std::string>> did;
    bool   note(double at, const std::string& s) { return did.push_back({at, s}), false; }
    bool   exists(int g) const override { return g >= 0 && g < 28; }
    int    named(const std::string& n) const override { return n.size() == 2 && n[0] == 'A' ? 14 + n[1] - '0' : -1; }
    int    physical(int) const override { return -1; }
    bool   canPwm(int) const override { return true; }
    bool   canAdc(int) const override { return true; }
    bool   canDac(int) const override { return false; }
    bool   canOutput(int) const override { return true; }
    double ownHertz(int) const override { return 490.0; }
    bool   input(int, Pull, double) override { return false; }
    bool   output(int g, bool high, double at) override { return note(at, std::to_string(g) + (high ? "+" : "-")); }
    bool   pwm(int g, double, double duty, double at) override { return note(at, std::to_string(g) + "~" + std::to_string(static_cast<int>(duty * 100.0 + 0.5))); }
    bool   analog(int, double, double) override { return false; }
    bool   release(int, double) override { return false; }
    double seen() const override { return t1; }
    bool   level(int, double t) override { return std::fmod(t, 0.5) < 0.25; }
    double share(int, double) override { return 0.5; }
    double edge(int, bool rising, double from, double to) override {
        const double at = rising ? 0.5 * std::floor(from / 0.5 + 1.0) : 0.5 * std::floor((from - 0.25) / 0.5 + 1.0) + 0.25;
        return at <= to ? at : kNever;
    }
};
struct Ran {
    std::string printed, mistake;
    int         line = 0;
    double      end  = 0.0;
};
Ran runs(const std::string& text, Language language, double seconds, NoPins& pins, const std::string& typed = "", double stop = kNever, int intBits = 0) {
    Program     p;
    ScriptError e;
    Pace        pace;
    Ran         r;
    if (language == Language::Arduino) pace.intBits = intBits ? intBits : 16;
    if (!p.load(text, language, pins, pace, e)) return r.mistake = e.text, r.line = e.line, r;
    p.start(0.0);
    if (!typed.empty()) p.type(typed);
    for (int k = 1; k <= static_cast<int>(seconds * 1000.0) && !p.over(); ++k) {
        pins.t1 = 1e-3 * k;
        if (pins.t1 > stop) p.interrupt(), stop = kNever;
        for (int guard = 0; p.clock() < pins.t1 && guard < 1000; ++guard) p.run(pins.t1);
        r.end = pins.t1;
    }
    r.printed = p.printed(), r.mistake = p.mistake().text, r.line = p.mistake().line;
    return r;
}

void testPython() {
    // This program printed the same with CPython 3.11.
    static const char* const kText = R"PY(from math import sqrt, pi
from collections import deque

class Shape:
    count = 0
    def __init__(self, name):
        self.name = name
        Shape.count += 1
    def area(self):
        return 0
    def __str__(self):
        return f"{self.name}: {self.area():.3f}"

class Circle(Shape):
    def __init__(self, r):
        super().__init__("circle")
        self.r = r
    def area(self):
        return pi * self.r ** 2

def fib(n, memo={}):
    if n < 2:
        return n
    if n not in memo:
        memo[n] = fib(n - 1) + fib(n - 2)
    return memo[n]

print(Circle(2), Shape("dot"), Shape.count)
print([fib(i) for i in range(10)], fib(90), 2 ** 100 if False else 2 ** 62)
print(7 // -2, -7 % 3, 7.5 // 2, 1e16, 0.1 + 0.2, 1 / 3, 10 / 5, 1e-7)
words = "the quick brown fox jumps over the lazy dog".split()
print(sorted(words, key=lambda w: (len(w), w)))
print({w: len(w) for w in words if len(w) > 4}, "-".join(reversed(words[:3])))
a, *rest = (1, 2, 3, 4)
print(a, rest, rest[::-1], rest[-1:], max(rest), sum(rest), any(x > 3 for x in rest))
print(f"{255:#x} {255:08b} {3.14159:>10.2f}| {'left':<8}| {1234567:,} {0.256:.1%} {'mid':^9}|")
try:
    [1, 2][5]
except IndexError as e:
    print("caught:", e)
finally:
    print("finally")
q = deque(maxlen=3)
for i in range(5):
    q.append(i)
print(list(q), sqrt(2), round(2.675, 2), round(-0.5), int("ff", 16), "%05.1f|%-5s|%d" % (3.14159, "ab", 42))
total = 0
for i in range(1, 100):
    if i % 3 == 0:
        continue
    if i > 20:
        break
    total += i
else:
    print("never")
print(total, None is None, not [], [1, [2, 3]] == [1, [2, 3]], "a" < "b" < "c", True + True)
print(*[1, 2], sep="; ", end=".\n")
)PY";
    static const char* const kSays = R"PY(circle: 12.566 dot: 0.000 2
[0, 1, 1, 2, 3, 5, 8, 13, 21, 34] 2880067194370816120 4611686018427387904
-4 2 3.0 1e+16 0.30000000000000004 0.3333333333333333 2.0 1e-07
['dog', 'fox', 'the', 'the', 'lazy', 'over', 'brown', 'jumps', 'quick']
{'quick': 5, 'brown': 5, 'jumps': 5} brown-quick-the
1 [2, 3, 4] [4, 3, 2] [4] 4 9 True
0xff 11111111       3.14| left    | 1,234,567 25.6%    mid   |
caught: list index out of range
finally
[2, 3, 4] 1.4142135623730951 2.67 0 255 003.1|ab   |42
147 True True True True 2
1; 2.
)PY";
    NoPins    pins;
    const Ran r  = runs(kText, Language::Python, 5.0, pins);
    size_t    at = 0;
    const std::string want = kSays;
    while (at < want.size() && at < r.printed.size() && r.printed[at] == want[at]) ++at;
    result(at == want.size() && r.mistake.empty(), "Python: a program prints what CPython prints", at == want.size() ? say("%d characters", static_cast<int>(at)) : "it differs from here on: " + r.printed.substr(at, 60) + " " + r.mistake);

    // Mistakes are found, and said with their line.
    struct Row {
        const char* text;
        int         line;
        const char* says;
    };
    std::string wrong;
    int         count = 0;
    for (const Row& row : {Row{"x = 1\nif x = 1:\n    pass\n", 2, "=="}, {"print('a'\nx = 2\n", 1, ""}, {"def f():\nreturn 1\n", 2, ""}, {"from time import slep\n", 1, "slep"}, {"x = [1, 2]\nprint(x[2])\n", 2, "IndexError"},
                           {"print(1 / 0)\n", 1, "ZeroDivisionError"}, {"a = 'x' + 1\n", 1, "TypeError"}, {"def f(a):\n    return a\nf()\n", 3, "missing"}, {"while True\n    pass\n", 1, ":"}, {"y = z + 1\n", 1, "NameError"},
                           {"from gpiozero import LED\nLED(99)\n", 2, "99"}, {"import RPi.GPIO as GPIO\nGPIO.output(17, 1)\n", 2, "setmode"}, {"x = 5\nx.append(1)\n", 2, "append"}, {"for i in 5:\n    pass\n", 1, "iterable"},
                           {"print 'hello'\n", 1, "brackets"}, {"  x = 1\n", 1, ""}, {"def f():\n    f()\nf()\n", 2, "RecursionError"}}) {
        const Ran m = runs(row.text, Language::Python, 3.0, pins);
        ++count;
        if (m.line != row.line || m.mistake.find(row.says) == std::string::npos) wrong += say(" [%d: ", m.line) + m.mistake + "]";
    }
    result(wrong.empty(), "Mistakes are found, with their line", say("%d programs with one", count) + wrong);

    // Time, threads, Ctrl+C, the console.
    const Ran s = runs("import time, threading\nfrom gpiozero import LED\nled = LED(17)\ndef blink():\n    while True:\n        led.on(); time.sleep(0.1)\n        led.off(); time.sleep(0.3)\n"
                       "threading.Thread(target=blink, daemon=True).start()\nname = input('Who? ')\nprint('Hello', name)\ntry:\n    while True:\n        time.sleep(1)\nexcept KeyboardInterrupt:\n    print('stopped')\n"
                       "finally:\n    print('done')\n",
                       Language::Python, 3.0, pins, "Ada", 1.0);
    int  ons = 0;
    bool beat = true;
    double last = -1.0;
    for (const auto& [t, what] : pins.did)
        if (what == "17+") beat = beat && (last < 0.0 || std::fabs(t - last - 0.4) < 1e-3), last = t, ++ons;
    result(s.printed.find("Who? Ada\nHello Ada\nstopped\ndone\n") != std::string::npos && ons == 3 && beat, "Threads, sleep, input and Ctrl+C", say("%d flashes in one second, 0.4 s apart; ended at %.3f s", ons, s.end));
}

// Programs whose result is known: what they print must be what the real thing prints.
void testPrograms() {
    std::string wrong;
    int         lines = 0, programs = 0;
    for (const Reference& p : kReferences) {
        NoPins            pins;
        const bool        sketch = p.language == Language::Arduino;
        const Ran         ran    = runs(p.text, p.language, sketch ? 5.0 : 60.0, pins, "", kNever, p.intBits);
        const std::string want   = p.prints;
        std::string       got    = ran.printed;
        if (sketch) got.erase(std::remove(got.begin(), got.end(), '\r'), got.end());
        got = got.substr(0, got.rfind("(the program has ended)"));
        size_t at = 0, from = 0;
        int    line = 1;
        while (at < want.size() && at < got.size() && want[at] == got[at])
            if (want[at++] == '\n') ++line, from = at;
        ++programs, lines += static_cast<int>(std::count(want.begin(), want.end(), '\n'));
        const auto here = [from](const std::string& s) { return "'" + s.substr(std::min(from, s.size()), s.find('\n', from) - from) + "'"; };
        if (at < want.size() || at < got.size() || !ran.mistake.empty()) wrong += say(" [%s, line %d: ", p.name, line) + here(got) + ", not " + here(want) + " " + ran.mistake + "]";
    }
    result(wrong.empty(), "Programs print what the real thing prints", say("%d programs, %d lines", programs, lines) + wrong);
}

// Programs that ask for too much end with a message; without the limits they would end the simulator, or never.
void testGreedy() {
    const auto times = [](const char* what, int n) {
        std::string s;
        for (int i = 0; i < n; ++i) s += what;
        return s;
    };
    const Language    py = Language::Python, ino = Language::Arduino;
    const std::string setup = "void setup() { int x = 1; ", rest = " }\nvoid loop() {}\n";
    struct Row {
        Language    language;
        std::string text;
        const char* says;  // in its message, or, if there is none, in what it prints
    };
    const std::vector<Row> rows = {
        // Memory
        {py, "a = [0] * 1000000000\n", "MemoryError"},
        {py, "s = 'x' * 2000000000\n", "MemoryError"},
        {py, "s = 'ab'\nwhile True:\n    s = s + s\n", "MemoryError"},
        {py, "a = [1, 2]\nwhile True:\n    a.extend(a)\n", "MemoryError"},
        {py, "a = []\nwhile True:\n    a = [a, a]\n", "MemoryError"},
        {py, "a = list(range(1000000000))\n", "MemoryError"},
        {py, "a = [[0] * 1000 for i in range(1000000)]\n", "MemoryError"},
        {py, "d = {}\ni = 0\nwhile True:\n    d[i] = str(i)\n    i += 1\n", "MemoryError"},
        {py, "x = 'a' * 1000000\nwhile True:\n    x = x.replace('a', 'bab')\n", "MemoryError"},
        {py, "x = ['a' * 500000] * 1000\nprint(len(''.join(x)))\n", "MemoryError"},
        {py, "print(len('x'.ljust(2000000000)))\n", "MemoryError"},
        {py, "s = '{0:>100000}' * 1000\nprint(len(s.format(5)))\n", "MemoryError"},
        {py, "print('%2000000000d' % 5)\n", "ValueError"},
        {py, "print(f'{5:2000000000d}')\n", "ValueError"},
        {py, "class A:\n    pass\na = A()\ni = 0\nwhile True:\n    hasattr(a, 'an attribute that nobody has, number ' + str(i))\n    i += 1\n", "MemoryError"},
        {py, "import threading, time\nwhile True:\n    threading.Thread(target=time.sleep, args=(1000,)).start()\n", "can't start new thread"},
        {py, "a = []\ntry:\n    while True:\n        a.append('x' * 1000)\nexcept MemoryError:\n    a = []\nb = [0] * 10000\nprint('goes on', len(b))\n", "goes on 10000"},
        {ino, "int a[1000000000];\n" + setup + rest, "cannot have this length"},
        {ino, "int a[1000][1000][1000];\n" + setup + rest, "so many elements"},
        {ino, "String s = \"ab\";\nvoid setup() { while (true) s = s + s; }\nvoid loop() {}\n", "too long"},
        // Depth
        {py, "def f(n):\n    return f(n + 1)\nf(0)\n", "RecursionError"},
        {ino, "int f(int n) { return f(n + 1); }\nvoid setup() { f(0); }\nvoid loop() {}\n", "too deeply"},
        {py, "class A:\n    def __str__(self):\n        return str(self)\nprint(A())\n", "RecursionError"},
        {py, "class A:\n    def __repr__(self):\n        return f'{[self]}'\nprint([A()])\n", "RecursionError"},
        {py, "def f(x):\n    return sorted([x], key=f)\nf(1)\n", "RecursionError"},
        {py, "a = []\nb = []\nfor i in range(30000):\n    a = [a]\n    b = [b]\nprint(a == b)\n", "RecursionError"},
        {py, "a = ()\nfor i in range(30000):\n    a = (a,)\nprint({a: 1})\n", "RecursionError"},
        {py, "x = [1]\nfor i in range(30000):\n    x = [x]\nx = 0\nprint('gone')\n", "gone"},
        {py, "class A(Exception):\n    pass\ne = A('x')\nfor i in range(10000):\n    e = A(e)\nprint(len(str(e)) < 1000, len(repr([e])) < 1000)\n", "True True"},
        // What would take for ever
        {py, "x = [1]\nfor i in range(60):\n    x = [x, x]\nprint(x == [x, x])\nprint(x)\n", "RuntimeError"},
        {py, "a = [0] * 50000\nprint(sorted([a] * 50000) == 5)\n", "RuntimeError"},
        {py, "x = 'a' * 1000000\ny = 'a' * 500000 + 'b'\nprint(y in x)\n", "RuntimeError"},
        {py, "def f(x):\n    for i in range(100000):\n        x += 1\n    return x\nprint('on it')\nprint(sorted(range(100000), key=f)[0])\n", "on it"},  // (it goes on for hours, and the lab with it)
        {py, "print(2 ** 100000)\n", "OverflowError"},
        // Programs that are nested too deeply, or too long
        {py, "x = " + times("(", 20000) + "1" + times(")", 20000) + "\n", "nested too deeply"},
        {py, "x = " + times("[", 20000) + times("]", 20000) + "\n", "nested too deeply"},
        {py, "f = 1\nprint(f'{" + times("(", 20000) + "f" + times(")", 20000) + "}')\n", "nested too deeply"},
        {py, "x = 1" + times(" + 1", 20000) + "\n", "too long"},
        {py, "x = " + times("not ", 20000) + "1\n", "nested too deeply"},
        {py, "x = " + times("-", 20000) + "1\n", "nested too deeply"},
        {py, "x = " + times("1 if 1 else ", 10000) + "1\n", "nested too deeply"},
        {py, "x = " + times("lambda: ", 10000) + "1\n", "nested too deeply"},
        {py, "x = 'a'" + times(".strip()", 10000) + "\n", "too long"},
        {py, "x = 5\nif x == 0:\n    print(0)\n" + times("elif x == 1:\n    pass\n", 5000), "nested too deeply"},
        {ino, setup + "x = " + times("(", 20000) + "1" + times(")", 20000) + ";" + rest, "nested too deeply"},
        {ino, setup + times("{", 20000) + times("}", 20000) + rest, "nested too deeply"},
        {ino, setup + times("if (x) ", 10000) + "x = 2;" + rest, "nested too deeply"},
        {ino, setup + "x = " + times("x ? 1 : ", 10000) + "2;" + rest, "nested too deeply"},
        {ino, setup + "x = " + times("(int)", 10000) + "x;" + rest, "nested too deeply"},
        {ino, setup + "x = " + times("x, ", 20000) + "2;" + rest, "too long"},
        {ino, "#define A B\n#define B A\n" + setup + "x = A;" + rest, "uses itself"},
        {ino, "#define A B B B B B B B B\n#define B C C C C C C C C\n#define C D D D D D D D D\n#define D E E E E E E E E\n#define E F F F F F F F F\n#define F G G G G G G G G\n#define G H H H H H H H H\n#define H 1\n" + setup + "x = A;" + rest, "too long"},
        {ino, "int a" + times("[1]", 20000) + ";\n" + setup + rest, "so many dimensions"}};
    std::string wrong;
    for (const Row& row : rows) {
        NoPins    pins;
        const Ran ran = runs(row.text, row.language, 20.0, pins);
        if ((ran.mistake.empty() ? ran.printed : ran.mistake).find(row.says) != std::string::npos) continue;
        wrong += " [" + row.text.substr(0, 60) + "...: " + (ran.mistake.empty() ? "no message" : ran.mistake) + "]";
    }
    result(wrong.empty(), "Programs that ask for too much end with a message", say("%d of them", static_cast<int>(rows.size())) + wrong);
}

void testSketch() {
    // 16-bit numbers as on an ATmega328P (int, unsigned, float for double).
    static const char* const kText = R"INO(void setup() {
  Serial.begin(115200);
  int x = 32767; x++; Serial.println(x);
  Serial.println(1000 * 1000); Serial.println(30000 + 30000); Serial.println(1000L * 1000);
  unsigned int u = 65535; u++; Serial.println(u); u--; Serial.println(u);
  long l = 1000 * 60; Serial.println(l); l = 1000L * 60; Serial.println(l);
  Serial.println(200 * 200 / 100); Serial.println(65535 / 2); Serial.println(0xFFFF + 1); Serial.println(sizeof(int)); Serial.println(sizeof(long)); Serial.println(sizeof(double));
  byte b = 255; Serial.println(b + 1); b++; Serial.println(b);
  Serial.println(5 - 10u); Serial.println(-1 < 1u); Serial.println(-1L < 1u);
  float f = 0.1; Serial.println(f, 10); double d = 0.1; Serial.println(d * 3 == 0.3);
  Serial.println(512 * 5.0 / 1023, 3); Serial.println(1023 * 100); Serial.println(1023 * 100L / 1024);
  Serial.println(1 << 15); Serial.println(1UL << 20); Serial.println(map(1023, 0, 1023, 0, 255));
  unsigned long start = 5; Serial.println(start - 10); Serial.println((int)70000L); Serial.println(round(2.5)); Serial.println(random(10) < 10);
}
void loop() {}
)INO";
    static const char* const kSays = R"INO(-32768
16960
-5536
1000000
0
65535
-5536
60000
-255
32767
0
2
4
4
256
0
65531
0
1
0.1000000000
1
2.502
-28772
99
-32768
1048576
255
4294967291
4464
3
1
)INO";
    NoPins    pins;
    const Ran r = runs(kText, Language::Arduino, 1.0, pins);
    std::string had = r.printed;
    had.erase(std::remove(had.begin(), had.end(), '\r'), had.end());
    // Interrupts, functions, arrays, millis(), PWM.
    pins.did.clear();
    const Ran t = runs("volatile int n = 0;\nint sum(const int a[], int k) { int s = 0; for (int i = 0; i < k; i++) s += a[i]; return s; }\nvoid tick() { n++; }\n"
                       "const int kAll[] = {3, 5, 7};\nvoid setup() { Serial.begin(9600); pinMode(2, INPUT_PULLUP); attachInterrupt(digitalPinToInterrupt(2), tick, FALLING); analogWrite(9, 128);\n"
                       "  Serial.println(sum(kAll, 3)); Serial.println(analogRead(A0)); }\nvoid loop() { static unsigned long last = 0; if (millis() - last >= 1000) { last = millis(); Serial.println(n); } }\n",
                       Language::Arduino, 2.5, pins);
    const Ran bad = runs("void setup() {\n  int x = 5\n  x++;\n}\nvoid loop() {}\n", Language::Arduino, 1.0, pins), other = runs("void setup() {}\nvoid loop() {\n  digitalWrit(3, HIGH);\n}\n", Language::Arduino, 1.0, pins);
    std::string tt = t.printed;
    tt.erase(std::remove(tt.begin(), tt.end(), '\r'), tt.end());
    result(had == kSays && r.mistake.empty() && tt == "15\n512\n2\n4\n" && bad.line == 2 && other.line == 3 && other.mistake.find("digitalWrit") != std::string::npos,
           "Arduino's C++: 16-bit numbers, interrupts, mistakes", say("%d results by the rules for its 16-bit numbers; ", static_cast<int>(std::count(had.begin(), had.end(), '\n'))) + "\"" + bad.mistake + "\"" + (tt == "15\n512\n2\n4\n" ? "" : " got: " + tt) + (had == kSays ? "" : " numbers: " + had) + say(" (lines %d, %d: ", bad.line, other.line) + other.mistake + ")");
}

// ---- Computers in circuits ---------------------------------------------------------------------------------------------------------------
void testBoards() {
    // Every board runs the program that a new one has, and its LED or its pin flashes once a second or so.
    std::string said;
    bool        ok = true;
    for (const Board& b : boards()) {
        for (int language = 0; language < (b.both ? 2 : 1); ++language) {
            Rig       r;
            const int k = r.board(b.is, language ? b.other : b.starter, {{b.led >= 0 ? b.pinOf(b.led) >= 0 ? b.led : 2 : 17, 1}}, 0, 0, 0, b.both ? Values{{"language", static_cast<double>(language)}} : Values{});
            r.resistor(330.0, 1, 2), r.model(Is::Led, "Red, 5 mm", {2, 0});
            r.build(1e-3);
            Edge   light;
            double most = 0.0;
            r.run(3.2, [&] { light.see(r.e.time(), b.led >= 0 ? r.pc(k).light() : r.v(1) / b.logic, 0.5), most = std::max(most, r.v(1)); });
            const bool good = r.pc(k).translated() && r.pc(k).mistake().text.empty() && r.pc(k).on() && light.up.size() == 4 && light.down.size() >= 3 && r.e.error().empty() && r.e.device(k).fault.empty();
            if (!good) ok = false;
            said += (said.empty() ? "" : ", ") + std::string(b.name) + say(language ? " in C++ %d" : " %d", static_cast<int>(light.up.size())) + (good ? "" : " (" + r.pc(k).mistake().text + r.e.error() + ")");
        }
    }
    result(ok, "Every board runs its first program", "flashes in 3.2 s: " + said);

    // An LED at a Raspberry Pi: the pin's own resistance, the resistor and the LED share 3.3 V.
    Rig       l;
    const int pi = l.board(Is::Pi4, "from gpiozero import LED\nLED(17).on()\nwhile True: pass\n", {{17, 1}});
    l.resistor(220.0, 1, 2);
    const int led = l.model(Is::Led, "Red, 5 mm", {2, 0});
    l.build(1e-3);
    l.run(0.3);
    const double i = l.i(led), pinOhms = (3.3 - l.v(1)) / i;
    (void)pi;
    // The converters: an Uno measures a divider, a Pico its own way, a Raspberry Pi through an MCP3008 over SPI.
    Rig       u;
    const int uno = u.board(Is::Uno, "void setup() { Serial.begin(115200); }\nvoid loop() { Serial.println(analogRead(A0)); delay(20); }\n", {{14, 1}}, 0, 2);
    u.resistor(10e3, 2, 1), u.resistor(4.7e3, 1, 0);
    u.build(1e-3), u.run(0.1);
    const int gotU = std::atoi(u.pc(uno).program().printed().c_str());
    Rig       c;
    const int pico = c.board(Is::Pico, "from machine import ADC\nfrom time import sleep\na = ADC(26)\nwhile True:\n    print(a.read_u16())\n    sleep(0.02)\n", {{26, 1}}, 0, 0, 2);
    c.resistor(10e3, 2, 1), c.resistor(4.7e3, 1, 0);
    c.build(1e-3), c.run(0.1);
    const double gotC = std::atof(c.pc(pico).program().printed().c_str()) / 65535.0;
    Rig          a;
    const int    five = a.board(Is::Pi5, "from gpiozero import MCP3008\nfrom time import sleep\np = MCP3008(channel=2)\nwhile True:\n    print(p.raw_value)\n    sleep(0.01)\n", {{11, 1}, {10, 2}, {9, 3}, {8, 4}}, 0, 0, 5);
    a.part(Is::Adc, {}, {0, 0, 6, 0, 0, 0, 0, 0, 5, 5, 0, 1, 3, 2, 4, 0});
    a.resistor(3e3, 5, 6), a.resistor(7e3, 6, 0);
    a.build(1e-3), a.run(0.05);
    const int gotA = std::atoi(a.pc(five).program().printed().c_str());
    result(i > 4e-3 && i < 8e-3 && std::fabs(pinOhms - boardOf(Is::Pi4).ohms) < 2.0 && std::abs(gotU - 327) <= 1 && std::fabs(gotC - 4.7 / 14.7) < 2e-3 && std::abs(gotA - 716) <= 1, "Pins and converters: an LED, an Uno, a Pico, an MCP3008 over SPI",
           say("LED %.3f mA, pin %.1f \xCE\xA9; Uno %d (327.4), Pico %.4f (%.4f), MCP3008 %d (716.8)", 1e3 * i, pinOhms, gotU, gotC, 4.7 / 14.7, gotA));
}

void testBoardLimits() {
    // PWM through a filter gives its share of the voltage; a servo turns 90 degrees for each millisecond that its pulse is
    // longer than 1.5 ms. (Servo.write(135) sends 544 + 135 / 180 * 1856 = 1936 us.)
    Rig       p;
    const int nano = p.board(Is::Nano, "#include <Servo.h>\nServo s;\nvoid setup() { analogWrite(5, 64); s.attach(9); s.write(135); }\nvoid loop() {}\n", {{5, 1}, {9, 3}}, 0, 4);
    p.resistor(1e4, 1, 2), p.capacitor(1e-6, 2, 0);
    const int servo = p.part(Is::Servo, {}, {3, 4, 0});
    p.build(1e-3), p.run(0.9);
    double sum = 0.0, t0 = p.e.time(), from = t0;
    p.run(1.0, [&] { sum += p.v(2) * (p.e.time() - t0), t0 = p.e.time(); });
    const double mean = sum / (t0 - from), angle = p.e.device(servo).seen(kAngle) * 180.0 / kPi;
    (void)nano;
    // Too much for a pin, 5 V at a pin for 3.3 V, too much for the supply.
    Rig       h;
    const int pi = h.board(Is::Pi4, "from gpiozero import Button\nfrom signal import pause\nb = Button(4)\npause()\n", {{4, 1}, {17, 2}});
    h.part(Is::Battery, {{"volts", 5.0}, {"ohms", 0.5}}, {1, 0});
    h.build(1e-3), h.run(0.1);
    const std::string fault = h.e.device(pi).fault;
    const bool        lives = h.pc(pi).on();
    Rig               b;
    const int         uno = b.board(Is::Uno, "void setup() { Serial.begin(9600); Serial.println(\"hello\"); }\nvoid loop() {}\n", {}, 0, 1);
    const int         s   = b.part(Is::Switch, {{"on", 0.0}}, {1, 2});
    b.resistor(1.0, 2, 0);
    b.build(1e-3), b.run(0.2);
    b.parts[static_cast<size_t>(s)].put("on", 1.0), b.e.device(s).set(b.parts[static_cast<size_t>(s)]), b.e.refresh(), b.run(0.25);
    const bool out = !b.pc(uno).on();
    b.parts[static_cast<size_t>(s)].put("on", 0.0), b.e.device(s).set(b.parts[static_cast<size_t>(s)]), b.e.refresh(), b.run(0.6);
    const bool again = b.pc(uno).on() && b.pc(uno).restarts() >= 1;
    result(std::fabs(mean - 5.0 * 64.0 / 255.0) < 0.06 && std::fabs(angle - 39.2) < 1.0 && fault.find("GPIO4") != std::string::npos && lives && out && again, "Boards: PWM, a servo, and what they do not survive",
           say("PWM 64/255: %.3f V; servo at %.1f\xC2\xB0 (39.2); ", mean, angle) + "\"" + fault + "\"; " + (out ? "goes out when its supply breaks down" : "stays on") + (again ? " and starts again" : ""));

    // A circuit that is changed while it runs: the program goes on where it was.
    const char* const kText = "import time\nfrom gpiozero import LED\nled = LED(17)\nn = 0\nwhile True:\n    n += 1\n    print(n)\n    led.toggle()\n    time.sleep(0.1)\n";
    Rig               one, two;
    const int         k1 = one.board(Is::Pi4, kText, {{17, 1}});
    one.resistor(1e3, 1, 0), one.capacitor(1e-6, 1, 0);
    one.build(1e-3), one.run(0.65);
    const int k2 = two.board(Is::Pi4, kText, {{17, 1}});
    two.resistor(1e3, 1, 0), two.capacitor(1e-6, 1, 0), two.resistor(1e3, 1, 0);
    two.e.accuracy.longest = 1e-3, two.e.build(two.nets);
    std::vector<std::vector<double>> was;
    for (int k = 0; k < one.e.count(); ++k) two.e.device(k).inherit(one.e.device(k)), was.push_back(one.e.local(k));
    const double before = one.v(1);
    two.e.start(one.e.time(), was);
    two.e.step(1.0);
    const double after = two.v(1);
    two.run(1.05);
    const std::string all = two.pc(k2).program().printed();
    (void)k1;
    result(all.find("1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n") == 0 && std::fabs(before - after) < 0.05, "A change of the circuit leaves programs and charges as they are", say("%.3f V before, %.3f V after; counted on to %d", before, after, static_cast<int>(std::count(all.begin(), all.end(), '\n'))));
}

// ---- The catalogue against its makers' data sheets -----------------------------------------------------------------------------------------
// Every named part is measured the way its data sheet does, at 25 °C and too briefly to warm up. What the sheet guarantees has to
// be kept, and what it calls typical has to be met within a third. circuit_tests.exe makers prints every number.
bool gTable = false;

class DataSheet {
public:
    static constexpr double kNone = -1e300;
    void most(const char* part, const std::string& what, double here, double most, const char* unit) { row(part, what, here, kNone, kNone, most, unit); }
    void least(const char* part, const std::string& what, double here, double least, const char* unit) { row(part, what, here, least, kNone, kNone, unit); }
    void between(const char* part, const std::string& what, double here, double least, double most, const char* unit) { row(part, what, here, least, kNone, most, unit); }
    void typical(const char* part, const std::string& what, double here, double typ, const char* unit, double least = kNone, double most = kNone) { row(part, what, here, least, typ, most, unit); }
    void row(const char* part, const std::string& what, double here, double least, double typ, double most, const char* unit) {
        const bool low = least != kNone && here < least - 1e-4 * std::fabs(least), high = most != kNone && here > most + 1e-4 * std::fabs(most), far_ = typ != kNone && off(here, typ) > 1.0 / 3.0;
        const auto one = [&](double x) { return showValue(x, unit, 3); };
        std::string says;
        if (least != kNone && most != kNone) says = one(least) + " to " + one(most);
        else if (least != kNone) says = "at least " + one(least);
        else if (most != kNone) says = "at most " + one(most);
        if (typ != kNone) says = "typically " + one(typ) + (says.empty() ? "" : ", " + says);
        parts_.insert(part);
        ++numbers_;
        if (typ != kNone && off(here, typ) > worst_) worst_ = off(here, typ), where_ = std::string(part) + ", " + what;
        if (low || high || far_) bad_ += (bad_.empty() ? "" : "; ") + std::string(part) + ", " + what + ": " + one(here) + " instead of " + says;
        table_ += "         " + wide(part, 22) + wide(what, 44) + wide(one(here), 12) + says + (low || high || far_ ? "   <--" : "") + '\n';
    }
    void report(const char* title) {
        result(bad_.empty(), title, bad_.empty() ? say("%d numbers of %d parts; the farthest from a typical one by %.0f %%: ", numbers_, static_cast<int>(parts_.size()), 100.0 * worst_) + where_ : bad_);
        if (gTable) *tReport += table_;
    }

private:
    static std::string wide(std::string s, int columns) {
        for (char c : s) columns -= (c & 0xC0) != 0x80;
        return s.append(static_cast<size_t>(std::max(1, columns)), ' ');
    }
    std::string           table_, bad_, where_;
    std::set<std::string> parts_;
    int                   numbers_ = 0;
    double                worst_ = 0.0;
};

// The capacitance (F) of what is added at net 2, at rest with a voltage of 'bias' and at one frequency.
template <class F>
double faradsOf(double bias, double hertz, F add) {
    double farads = 0.0;
    for (int with = 1; with >= 0; --with) {  // (less what the net has by itself)
        Rig       r;
        const int s = r.part(Is::Sine, {{"volts", 1e-3}, {"hertz", hertz}, {"offset", bias}, {"ohms", 1e-6}}, {1, 0});
        r.resistor(100.0, 1, 2);
        if (with) add(r);
        r.rest();
        std::vector<std::complex<double>> x;
        r.e.response(s, 2.0 * kPi * hertz, x);
        farads += (with ? 1.0 : -1.0) * ((x[1] / x[2] - 1.0) / 100.0).imag() / (2.0 * kPi * hertz);
    }
    return farads;
}

void testDiodeSheets() {
    DataSheet  d;
    const auto drop = [](const char* name, double amps) {
        Rig r;
        r.model(Is::Diode, name, {1, 0}, {{"rise", 1e-3}}), r.part(Is::CurrentSource, {{"amps", amps}}, {1, 0});
        r.rest();
        return r.v(1);
    };
    // How long it goes on conducting backwards when its voltage is turned round, until no more than 'left' flows.
    const auto recovery = [&](const char* name, double amps, double back, double ohms, double left) {
        const Part   p = Rig::make(Is::Diode, {{"rise", 1e-3}}, name);
        const double turn = std::max(2e-7, 20.0 * p.get("transit")), end = turn + std::max(5e-8, 10.0 * p.get("transit"));
        Rig          r;
        r.part(Is::Generator, {{"shape", 4.0}, {"low", drop(name, amps) + amps * ohms}, {"high", -back}, {"hertz", 1.0 / (4.0 * end)}, {"duty", 90.0}, {"delay", turn}, {"rise", 1e-10}, {"ohms", 1e-3}}, {1, 0});
        r.resistor(ohms, 1, 2);
        const int k = r.add(p, {2, 0});
        r.build((end - turn) / 1000.0);
        Edge zero, over;
        r.run(end, [&] { zero.see(r.e.time(), r.i(k), 0.0), over.see(r.e.time(), r.i(k), -left); });
        return zero.down.empty() || over.up.empty() ? 1.0 : over.up.back() - zero.down[0];
    };
    const auto leak = [](const char* name, double volts) {
        Rig       r;
        const int k = r.model(Is::Diode, name, {1, 0}, {{"rise", 1e-3}});
        r.volts(-volts, 1);
        r.rest();
        return -r.i(k);
    };
    const auto farads = [](const char* name, double volts) {
        return faradsOf(-volts, 1e6, [&](Rig& r) { r.model(Is::Diode, name, {2, 0}, {{"rise", 1e-3}}); });
    };
    d.most("1N4148", "voltage at 10 mA", drop("1N4148", 0.01), 1.0, "V");
    d.most("1N4148", "reverse current at 20 V", leak("1N4148", 20.0), 25e-9, "A");
    d.most("1N4148", "capacitance at 0 V, 1 MHz", farads("1N4148", 0.0), 4e-12, "F");
    d.most("1N4148", "recovery, 10 mA to -10 mA, to 1 mA", recovery("1N4148", 0.01, 1.0 - drop("1N4148", 0.01), 100.0, 1e-3), 8e-9, "s");
    d.most("1N4148", "recovery, 10 mA to 6 V, 100 \xCE\xA9", recovery("1N4148", 0.01, 6.0, 100.0, 1e-3), 4e-9, "s");
    d.most("1N4007", "voltage at 1 A", drop("1N4007", 1.0), 1.1, "V");
    d.most("1N4007", "reverse current at 1000 V", leak("1N4007", 1000.0), 5e-6, "A");
    d.typical("1N4007", "capacitance at 4 V, 1 MHz", farads("1N4007", 4.0), 15e-12, "F");
    d.most("1N5408", "voltage at 3 A", drop("1N5408", 3.0), 1.2, "V");
    d.typical("1N5408", "capacitance at 4 V, 1 MHz", farads("1N5408", 4.0), 30e-12, "F");
    d.most("UF4007", "voltage at 1 A", drop("UF4007", 1.0), 1.7, "V");
    d.typical("UF4007", "capacitance at 4 V, 1 MHz", farads("UF4007", 4.0), 17e-12, "F");
    d.most("UF4007", "recovery, 0.5 A to -1 A, to 0.25 A", recovery("UF4007", 0.5, 50.0 - drop("UF4007", 0.5), 50.0, 0.25), 75e-9, "s");
    d.most("1N5819", "voltage at 1 A", drop("1N5819", 1.0), 0.6, "V");
    d.most("1N5819", "voltage at 3.1 A", drop("1N5819", 3.1), 0.9, "V");
    d.most("1N5819", "reverse current at 40 V", leak("1N5819", 40.0), 1e-3, "A");
    d.typical("1N5819", "capacitance at 4 V, 1 MHz", farads("1N5819", 4.0), 110e-12, "F");
    for (const auto& [amps, volts] : {std::pair<double, double>{1e-4, 0.24}, {1e-3, 0.32}, {1e-2, 0.40}, {0.03, 0.50}, {0.1, 0.80}}) d.most("BAT85", "voltage at " + showValue(amps, "A", 2), drop("BAT85", amps), volts, "V");
    d.most("BAT85", "reverse current at 25 V", leak("BAT85", 25.0), 2e-6, "A");
    d.most("BAT85", "capacitance at 1 V, 1 MHz", farads("BAT85", 1.0), 10e-12, "F");
    d.most("BAT85", "recovery, 10 mA to -10 mA, to 1 mA", recovery("BAT85", 0.01, 1.0 - drop("BAT85", 0.01), 100.0, 1e-3), 5e-9, "s");
    struct Row {
        const char* name;
        double      amps, least, most, ohms;
    };
    for (const Row& z : {Row{"BZX55C3V3", 5e-3, 3.1, 3.5, 85.0}, {"BZX55C5V1", 5e-3, 4.8, 5.4, 35.0}, {"BZX55C9V1", 5e-3, 8.5, 9.6, 10.0}, {"BZX55C12", 5e-3, 11.4, 12.7, 20.0},
                         {"1N4733A", 0.049, 5.1 * 0.95, 5.1 * 1.05, 7.0}, {"1N4742A", 0.021, 12.0 * 0.95, 12.0 * 1.05, 9.0}}) {
        double u[2];
        for (int k = 0; k < 2; ++k) {
            Rig r;
            r.model(Is::Zener, z.name, {0, 1}, {{"rise", 1e-3}}), r.part(Is::CurrentSource, {{"amps", z.amps * (1.0 + 0.01 * k)}}, {1, 0});
            r.rest();
            u[k] = r.v(1);
        }
        const std::string at = showValue(z.amps, "A", 2);
        d.between(z.name, "voltage at " + at, u[0], z.least, z.most, "V");
        d.most(z.name, "resistance at " + at, (u[1] - u[0]) / (0.01 * z.amps), z.ohms, "\xCE\xA9");
    }
    d.report("Diodes keep to their data sheets");
}

void testTransistorSheets() {
    DataSheet  d;
    const auto turned = [](Is is) { return is == Is::Pnp ? -1.0 : 1.0; };
    // The gain, and the voltage at the base, for this much current into the collector at this voltage.
    const auto gain = [&](Is is, const char* name, double ic, double vce, double* vbe = nullptr) {
        const double s = turned(is);
        double       lo = 1e-9, hi = 5.0, beta = 0.0;
        for (int k = 0; k < 44; ++k) {
            const double ib = std::sqrt(lo * hi);
            Rig          r;
            const int    q = r.model(is, name, {1, 2, 0}, {{"rise", 1e-3}});
            r.volts(s * vce, 1), r.part(Is::CurrentSource, {{"amps", s * ib}}, {2, 0});
            r.rest();
            const double i = s * r.i(q, 0);
            (i > ic ? hi : lo) = ib, beta = i / ib;
            if (vbe) *vbe = s * r.v(2);
        }
        return beta;
    };
    const auto saturated = [&](Is is, const char* name, double ic, double ib, bool base) {
        const double s = turned(is);
        Rig          r;
        r.model(is, name, {1, 2, 0}, {{"rise", 1e-3}}), r.part(Is::CurrentSource, {{"amps", s * ic}}, {1, 0}), r.part(Is::CurrentSource, {{"amps", s * ib}}, {2, 0});
        r.rest();
        return s * r.v(base ? 2 : 1);
    };
    // The frequency at which its gain would be down to 1, from its gain at a lower one.
    const auto transit = [&](Is is, const char* name, double ic, double vce, double hertz) {
        const double s = turned(is), ib = ic / gain(is, name, ic, vce);
        Rig          r;
        const int    a = r.part(Is::Sine, {{"volts", 1e-3}, {"hertz", hertz}, {"ohms", 1e-6}}, {1, 0});
        r.capacitor(1.0, 1, 4), r.resistor(1e4, 4, 2), r.model(is, name, {3, 2, 0}, {{"rise", 1e-3}});
        r.part(Is::CurrentSource, {{"amps", s * ib}}, {2, 0}), r.volts(s * (vce + ic), 5), r.resistor(1.0, 5, 3);
        r.rest();
        std::vector<std::complex<double>> x;
        r.e.response(a, 2.0 * kPi * hertz, x);
        return hertz * std::abs(x[3] / ((x[4] - x[2]) / 1e4));
    };
    const auto farads = [&](Is is, const char* name, double volts) {
        return faradsOf(turned(is) * volts, 1e6, [&](Rig& r) { r.model(is, name, {2, 0, 3}, {{"rise", 1e-3}}), r.resistor(1e9, 3, 0); });
    };
    struct Row {
        const char* name;
        Is          is;
        double      ic, vce, least, typ, most;
    };
    const double no = DataSheet::kNone;
    for (const Row& q : {Row{"2N3904", Is::Npn, 1e-4, 1.0, 40, no, no}, {"2N3904", Is::Npn, 1e-3, 1.0, 70, no, no}, {"2N3904", Is::Npn, 1e-2, 1.0, 100, no, 300}, {"2N3904", Is::Npn, 0.05, 1.0, 60, no, no}, {"2N3904", Is::Npn, 0.1, 1.0, 30, no, no},
                         {"2N3906", Is::Pnp, 1e-4, 1.0, 60, no, no}, {"2N3906", Is::Pnp, 1e-3, 1.0, 80, no, no}, {"2N3906", Is::Pnp, 1e-2, 1.0, 100, no, 300}, {"2N3906", Is::Pnp, 0.05, 1.0, 60, no, no}, {"2N3906", Is::Pnp, 0.1, 1.0, 30, no, no},
                         {"2N2222A", Is::Npn, 1e-4, 10.0, 35, no, no}, {"2N2222A", Is::Npn, 1e-3, 10.0, 50, no, no}, {"2N2222A", Is::Npn, 1e-2, 10.0, 75, no, no}, {"2N2222A", Is::Npn, 0.15, 10.0, 100, no, 300}, {"2N2222A", Is::Npn, 0.15, 1.0, 50, no, no}, {"2N2222A", Is::Npn, 0.5, 10.0, 40, no, no},
                         {"BC547B", Is::Npn, 1e-5, 5.0, no, 150, no}, {"BC547B", Is::Npn, 2e-3, 5.0, 200, 290, 450}, {"BC547B", Is::Npn, 0.1, 5.0, no, 180, no},
                         {"BC557B", Is::Pnp, 1e-5, 5.0, no, 150, no}, {"BC557B", Is::Pnp, 2e-3, 5.0, 180, 290, 460}, {"BC557B", Is::Pnp, 0.1, 5.0, no, 180, no},
                         {"BD139", Is::Npn, 5e-3, 2.0, 25, no, no}, {"BD139", Is::Npn, 0.15, 2.0, 40, no, 250}, {"BD139", Is::Npn, 0.5, 2.0, 25, no, no},
                         {"BD140", Is::Pnp, 5e-3, 2.0, 25, no, no}, {"BD140", Is::Pnp, 0.15, 2.0, 40, no, 250}, {"BD140", Is::Pnp, 0.5, 2.0, 25, no, no},
                         {"TIP31C", Is::Npn, 1.0, 4.0, 25, no, no}, {"TIP31C", Is::Npn, 3.0, 4.0, 10, no, 50}, {"TIP32C", Is::Pnp, 1.0, 4.0, 25, no, no}, {"TIP32C", Is::Pnp, 3.0, 4.0, 10, no, 50}})
        d.row(q.name, "gain at " + showValue(q.ic, "A", 2) + ", " + showValue(q.vce, "V", 2), gain(q.is, q.name, q.ic, q.vce), q.least, q.typ, q.most, "");
    struct Full {
        const char* name;
        Is          is;
        double      ic, ib, most, least, base;  // the collector's voltage at most; the base's from .. to
    };
    for (const Full& q : {Full{"2N3904", Is::Npn, 0.01, 1e-3, 0.2, 0.65, 0.85}, {"2N3904", Is::Npn, 0.05, 5e-3, 0.3, no, 0.95}, {"2N3906", Is::Pnp, 0.01, 1e-3, 0.25, 0.65, 0.85}, {"2N3906", Is::Pnp, 0.05, 5e-3, 0.4, no, 0.95},
                          {"2N2222A", Is::Npn, 0.15, 0.015, 0.3, 0.6, 1.2}, {"2N2222A", Is::Npn, 0.5, 0.05, 1.0, no, 2.0}, {"BC547B", Is::Npn, 0.01, 5e-4, 0.25, no, no}, {"BC547B", Is::Npn, 0.1, 5e-3, 0.6, no, no},
                          {"BC557B", Is::Pnp, 0.01, 5e-4, 0.3, no, no}, {"BC557B", Is::Pnp, 0.1, 5e-3, 0.65, no, no}, {"BD139", Is::Npn, 0.5, 0.05, 0.5, no, no}, {"BD140", Is::Pnp, 0.5, 0.05, 0.5, no, no},
                          {"TIP31C", Is::Npn, 3.0, 0.375, 1.2, no, no}, {"TIP32C", Is::Pnp, 3.0, 0.375, 1.2, no, no}}) {
        const std::string at = showValue(q.ic, "A", 2) + " with " + showValue(q.ib, "A", 2) + " at the base";
        d.most(q.name, "saturated, " + at, saturated(q.is, q.name, q.ic, q.ib, false), q.most, "V");
        if (q.base != no) d.row(q.name, "base, " + at, saturated(q.is, q.name, q.ic, q.ib, true), q.least, no, q.base, "V");
    }
    for (const Row& q : {Row{"BC547B", Is::Npn, 2e-3, 5.0, 0.55, no, 0.70}, {"BC547B", Is::Npn, 1e-2, 5.0, no, no, 0.77}, {"BC557B", Is::Pnp, 2e-3, 5.0, 0.55, no, 0.70}, {"BC557B", Is::Pnp, 1e-2, 5.0, no, no, 0.82},
                         {"BD139", Is::Npn, 0.5, 2.0, no, no, 1.0}, {"BD140", Is::Pnp, 0.5, 2.0, no, no, 1.0}, {"TIP31C", Is::Npn, 3.0, 4.0, no, no, 1.8}, {"TIP32C", Is::Pnp, 3.0, 4.0, no, no, 1.8}}) {
        double vbe = 0.0;
        gain(q.is, q.name, q.ic, q.vce, &vbe);
        d.row(q.name, "base at " + showValue(q.ic, "A", 2) + ", " + showValue(q.vce, "V", 2), vbe, q.least, q.typ, q.most, "V");
    }
    struct Quick {
        const char* name;
        Is          is;
        double      ic, vce, hertz, least, typ;   // the transit frequency
        double      volts, most;                  // the capacitance of its output
    };
    for (const Quick& q : {Quick{"2N3904", Is::Npn, 0.01, 20.0, 1e8, 300e6, no, 5.0, 4e-12}, {"2N3906", Is::Pnp, 0.01, 20.0, 1e8, 250e6, no, 5.0, 4.5e-12}, {"2N2222A", Is::Npn, 0.02, 20.0, 1e8, 300e6, no, 10.0, 8e-12},
                           {"BC547B", Is::Npn, 0.01, 5.0, 1e8, 150e6, 300e6, 10.0, 4.5e-12}, {"BC557B", Is::Pnp, 0.01, 5.0, 1e8, no, 320e6, 10.0, 6e-12}, {"TIP31C", Is::Npn, 0.5, 10.0, 1e6, 3e6, no, 0.0, 0.0}, {"TIP32C", Is::Pnp, 0.5, 10.0, 1e6, 3e6, no, 0.0, 0.0}}) {
        d.row(q.name, "transit frequency, " + showValue(q.ic, "A", 2) + ", " + showValue(q.vce, "V", 2), transit(q.is, q.name, q.ic, q.vce, q.hertz), q.least, q.typ, no, "Hz");
        if (q.most > 0.0) d.most(q.name, "output capacitance at " + showValue(q.volts, "V", 2), farads(q.is, q.name, q.volts), q.most, "F");
    }
    // The base the wrong way round: where 10 uA flow, or how much flows at its rating.
    const auto reversed = [&](Is is, const char* name, double amps, double volts) {
        const double s = turned(is);
        Rig          r;
        const int    q = r.model(is, name, {3, 2, 0}, {{"rise", 1e-3}});
        r.resistor(1e12, 3, 0);
        if (amps > 0.0) r.part(Is::CurrentSource, {{"amps", s * amps}}, {0, 2});
        else r.volts(-s * volts, 2);
        r.rest();
        return amps > 0.0 ? -s * r.v(2) : -s * r.i(q, 1);
    };
    for (const auto& [name, is, volts] : {std::tuple<const char*, Is, double>{"2N3904", Is::Npn, 6.0}, {"BC547B", Is::Npn, 6.0}, {"2N2222A", Is::Npn, 6.0}, {"2N3906", Is::Pnp, 5.0}, {"BC557B", Is::Pnp, 5.0}})
        d.least(name, "base in reverse, at 10 \xC2\xB5" "A", reversed(is, name, 1e-5, 0.0), volts, "V");
    for (const auto& [name, is, amps] : {std::tuple<const char*, Is, double>{"BD139", Is::Npn, 1e-5}, {"BD140", Is::Pnp, 1e-5}, {"TIP31C", Is::Npn, 1e-3}, {"TIP32C", Is::Pnp, 1e-3}})
        d.most(name, "base in reverse, at 5 V", reversed(is, name, 0.0, 5.0), amps, "A");
    d.report("Bipolar transistors keep to their data sheets");
}

void testMosfetSheets() {
    DataSheet  d;
    const auto turned = [](Is is) { return is == Is::Pmos ? -1.0 : 1.0; };
    const auto on = [&](Is is, const char* name, double vgs, double id) {
        const double s = turned(is);
        Rig          r;
        r.model(is, name, {1, 2, 0}, {{"rise", 1e-3}}), r.part(Is::CurrentSource, {{"amps", s * id}}, {1, 0}), r.volts(s * vgs, 2);
        r.rest();
        return s * r.v(1) / id;
    };
    const auto opens = [&](Is is, const char* name, double id) {  // with its gate at its drain
        const double s = turned(is);
        Rig          r;
        r.model(is, name, {1, 1, 0}, {{"rise", 1e-3}}), r.part(Is::CurrentSource, {{"amps", s * id}}, {1, 0});
        r.rest();
        return s * r.v(1);
    };
    const auto slope = [&](Is is, const char* name, double id, double vds) {
        const double s = turned(is);
        const auto   amps = [&](double vgs) {
            Rig       r;
            const int q = r.model(is, name, {1, 2, 0}, {{"rise", 1e-3}});
            r.volts(s * vds, 1), r.volts(s * vgs, 2);
            r.rest();
            return s * r.i(q, 0);
        };
        double lo = 0.0, hi = 20.0;
        for (int k = 0; k < 40; ++k) (amps(0.5 * (lo + hi)) > id ? hi : lo) = 0.5 * (lo + hi);
        return (amps(lo + 1e-3) - amps(lo - 1e-3)) / 2e-3;
    };
    // The three capacitances: into the gate, into the drain, and from the drain to the gate.
    const auto farads = [&](Is is, const char* name, double vds, int which) {
        const double s = turned(is);
        if (which == 0) return faradsOf(0.0, 1e6, [&](Rig& r) { r.model(is, name, {3, 2, 0}, {{"rise", 1e-3}}), r.volts(s * vds, 3); });
        if (which == 1) return faradsOf(s * vds, 1e6, [&](Rig& r) { r.model(is, name, {2, 0, 0}, {{"rise", 1e-3}}); });
        Rig       r;
        const int a = r.part(Is::Sine, {{"volts", 1e-3}, {"hertz", 1e6}, {"offset", s * vds}, {"ohms", 1e-6}}, {1, 0});
        r.model(is, name, {1, 2, 0}, {{"rise", 1e-3}}), r.resistor(0.1, 2, 0);
        r.rest();
        std::vector<std::complex<double>> x;
        r.e.response(a, 2.0 * kPi * 1e6, x);
        return std::abs(x[2] / x[1]) / 0.1 / (2.0 * kPi * 1e6);
    };
    struct Row {
        const char* name;
        Is          is;
        double      vgs, id, typ, most;
    };
    const double no = DataSheet::kNone;
    for (const Row& q : {Row{"IRLZ44N", Is::Nmos, 10.0, 25.0, no, 0.022}, {"IRLZ44N", Is::Nmos, 5.0, 25.0, no, 0.025}, {"IRLZ44N", Is::Nmos, 4.0, 21.0, no, 0.035}, {"2N7000", Is::Nmos, 10.0, 0.5, 1.2, 5.0}, {"2N7000", Is::Nmos, 4.5, 0.075, 1.8, 5.3},
                         {"AO3400A", Is::Nmos, 10.0, 5.7, 0.018, 0.0265}, {"AO3400A", Is::Nmos, 4.5, 5.0, 0.019, 0.032}, {"AO3400A", Is::Nmos, 2.5, 3.0, 0.024, 0.048}, {"IRF540N", Is::Nmos, 10.0, 16.0, no, 0.044},
                         {"AO3401A", Is::Pmos, 10.0, 4.0, 0.041, 0.050}, {"AO3401A", Is::Pmos, 4.5, 3.5, 0.047, 0.060}, {"AO3401A", Is::Pmos, 2.5, 2.5, 0.060, 0.085}, {"IRF9540N", Is::Pmos, 10.0, 11.0, no, 0.117}, {"BS250", Is::Pmos, 10.0, 0.2, no, 14.0}})
        d.row(q.name, "on-resistance at " + showValue(q.vgs, "V", 2) + ", " + showValue(q.id, "A", 2), on(q.is, q.name, q.vgs, q.id), no, q.typ, q.most, "\xCE\xA9");
    struct More {
        const char* name;
        Is          is;
        double      amps, least, typ, most;              // the threshold, for this current
        double      id, vds, siemensLeast, siemens;      // the slope there
        double      volts, in, out, over;                // capacitances
    };
    for (const More& q : {More{"IRLZ44N", Is::Nmos, 250e-6, 1.0, no, 2.0, 25.0, 25.0, 21.0, no, 25.0, 1700e-12, 400e-12, 150e-12}, {"IRF540N", Is::Nmos, 250e-6, 2.0, no, 4.0, 16.0, 50.0, 21.0, no, 25.0, 1960e-12, 250e-12, 40e-12},
                          {"2N7000", Is::Nmos, 1e-3, 0.8, 2.1, 3.0, 0.2, 10.0, 0.1, 0.32, 25.0, 20e-12, 11e-12, 4e-12}, {"AO3400A", Is::Nmos, 250e-6, 0.65, 1.05, 1.45, no, no, no, no, 15.0, 630e-12, 75e-12, 50e-12},
                          {"AO3401A", Is::Pmos, 250e-6, 0.5, 0.9, 1.3, no, no, no, no, 15.0, 645e-12, 80e-12, 55e-12}, {"IRF9540N", Is::Pmos, 250e-6, 2.0, no, 4.0, 11.0, 50.0, 5.3, no, 25.0, 1300e-12, 400e-12, 240e-12},
                          {"BS250", Is::Pmos, 1e-3, 1.0, no, 3.5, 0.2, 10.0, no, 0.15, 10.0, 60e-12, no, no}}) {
        d.row(q.name, "threshold at " + showValue(q.amps, "A", 2), opens(q.is, q.name, q.amps), q.least, q.typ, q.most, "V");
        if (q.id != no) d.row(q.name, "transconductance at " + showValue(q.id, "A", 2), slope(q.is, q.name, q.id, q.vds), q.siemensLeast, q.siemens, no, "S");
        const std::string at = " at " + showValue(q.volts, "V", 2);
        d.typical(q.name, "input capacitance" + at, farads(q.is, q.name, q.volts, 0), q.in, "F");
        if (q.out != no) d.typical(q.name, "output capacitance" + at, farads(q.is, q.name, q.volts, 1), q.out, "F");
        if (q.over != no) d.typical(q.name, "gate-drain capacitance" + at, farads(q.is, q.name, q.volts, 2), q.over, "F");
    }
    d.report("MOSFETs keep to their data sheets");
}

void testChipSheets() {
    DataSheet    d;
    const double no = DataSheet::kNone;
    // Op-amps. The bandwidth: the frequency times the gain without feedback, at 1/20 of what the sheet says.
    struct Amp {
        const char* name;
        double      up, down;                   // its supplies
        double      hertz;                      // gain times bandwidth
        double      slew, slewLeast, jump;      // V/s; the test's jump in V
        double      own, ownMost;               // A for each amplifier
        double      load, topTyp, topLeast;     // ohms to the middle; the highest voltage of its output
        double      bottomTyp, bottomMost;      // the lowest
        double      brief;                      // A into a short circuit
    };
    for (const Amp& a : {Amp{"LM358", 30.0, 0.0, 0.7e6, 0.3e6, no, 5.0, 350e-6, 600e-6, 1e4, 28.0, 27.0, no, no, 0.04}, {"MCP6002", 5.5, 0.0, 1e6, 0.6e6, no, 3.0, 100e-6, 170e-6, 1e4, no, 5.475, no, 0.025, 0.023},
                         {"TL072", 15.0, -15.0, 3e6, 20e6, 8e6, 10.0, 1.4e-3, 2.5e-3, 1e4, 13.5, 12.0, -13.5, -12.0, no}, {"NE5532", 15.0, -15.0, 12e6, 5e6, no, 10.0, 3e-3, 8e-3, 600.0, no, 12.0, no, -12.0, 0.038},
                         {"LM741", 15.0, -15.0, no, 0.5e6, no, 10.0, 1.7e-3, 2.8e-3, 1e4, 14.0, 12.0, -14.0, -12.0, 0.025}}) {
        const double middle = 0.5 * (a.up + a.down);
        if (a.hertz != no) {
            const double f = a.hertz / 20.0;
            Rig          r;
            const int    s = r.part(Is::Sine, {{"volts", 1e-3}, {"hertz", f}, {"offset", middle}, {"ohms", 1e-6}}, {1, 0});
            r.model(Is::OpAmp, a.name, {1, 2, 2, 3, 4}), r.volts(a.up, 3), r.volts(a.down, 4);
            r.rest();
            std::vector<std::complex<double>> x;
            r.e.response(s, 2.0 * kPi * f, x);
            d.typical(a.name, "gain times bandwidth", f * std::abs(x[2] / (x[1] - x[2])), a.hertz, "Hz");
        }
        {
            const double start = 1.5 * (std::fabs(middle) + 0.5 * a.jump) / a.slew;  // (it comes from 0 V)
            Rig          r;
            r.part(Is::Generator, {{"shape", 4.0}, {"low", middle - 0.5 * a.jump}, {"high", middle + 0.5 * a.jump}, {"hertz", a.slew / a.jump / 20.0}, {"duty", 50.0}, {"delay", start}, {"rise", 1e-9}, {"ohms", 1.0}}, {1, 0});
            r.model(Is::OpAmp, a.name, {1, 2, 2, 3, 4}), r.volts(a.up, 3), r.volts(a.down, 4);
            r.build(a.jump / a.slew / 100.0);
            Edge from, to;
            r.run(start + 3.0 * a.jump / a.slew, [&] { from.see(r.e.time(), r.v(2), middle - 0.2 * a.jump), to.see(r.e.time(), r.v(2), middle + 0.2 * a.jump); });
            d.typical(a.name, "slew rate", from.up.empty() || to.up.empty() ? 0.0 : 0.4 * a.jump / (to.up.back() - from.up.back()), a.slew, "V/s", a.slewLeast);
        }
        Rig       q;
        const int k = q.model(Is::OpAmp, a.name, {5, 2, 2, 3, 4});
        q.volts(a.up, 3), q.volts(a.down, 4), q.volts(middle, 5);
        q.rest();
        d.typical(a.name, "own current", q.i(k, 3), a.own, "A", no, a.ownMost);
        for (int up = 1; up >= 0; --up) {
            Rig r;
            r.model(Is::OpAmp, a.name, {up ? 6 : 5, up ? 5 : 6, 2, 3, 4});
            r.volts(a.up, 3), r.volts(a.down, 4), r.volts(middle, 5), r.volts(middle + 0.5, 6), r.resistor(a.load, 2, 5);
            r.rest();
            const std::string what = std::string(up ? "highest" : "lowest") + " output with " + showValue(a.load, "\xCE\xA9", 2);
            if (up) d.row(a.name, what, r.v(2), a.topLeast, a.topTyp, no, "V");
            else if (a.bottomMost != no) d.row(a.name, what, r.v(2), no, a.bottomTyp, a.bottomMost, "V");
        }
        if (a.brief != no) {
            Rig r;
            r.model(Is::OpAmp, a.name, {6, 5, 2, 3, 4}), r.volts(a.up, 3), r.volts(a.down, 4), r.volts(middle, 5), r.volts(middle + 1.0, 6), r.resistor(1e-3, 2, 5);
            r.rest();
            d.typical(a.name, "current into a short circuit", (r.v(2) - middle) / 1e-3, a.brief, "A");
        }
    }
    Rig c;
    c.part(Is::Comparator, {}, {0, 1, 2, 3, 0}), c.volts(1.0, 1), c.volts(5.0, 3), c.part(Is::CurrentSource, {{"amps", 4e-3}}, {2, 0});
    c.rest();
    d.typical("LM393", "output pulled down, 4 mA", c.v(2), 0.15, "V", no, 0.4);

    // The 555 pushes and pulls.
    const auto timer = [](const char* name, double supply, double amps, bool high, int pin) {
        Rig r;  // {GND, TRIG, OUT, RESET, CTRL, THR, DIS, VCC}
        r.model(Is::Timer, name, {0, high ? 0 : 1, 2, 1, 4, high ? 0 : 1, 3, 1}), r.volts(supply, 1), r.capacitor(1e-8, 4, 0);
        r.part(Is::CurrentSource, {{"amps", amps}}, high ? std::vector<int>{0, pin} : std::vector<int>{pin, 0});
        r.build(1e-5), r.run(2e-3);
        return r.v(pin);
    };
    d.typical("NE555", "high at 15 V, 100 mA", timer("NE555", 15.0, 0.1, true, 2), 13.3, "V", 12.75);
    d.typical("NE555", "high at 15 V, 200 mA", timer("NE555", 15.0, 0.2, true, 2), 12.5, "V");
    d.typical("NE555", "high at 5 V, 100 mA", timer("NE555", 5.0, 0.1, true, 2), 3.3, "V", 2.75);
    d.typical("NE555", "low at 15 V, 10 mA", timer("NE555", 15.0, 0.01, false, 2), 0.1, "V", no, 0.25);
    d.typical("NE555", "low at 15 V, 50 mA", timer("NE555", 15.0, 0.05, false, 2), 0.4, "V", no, 0.75);
    d.most("NE555", "low at 15 V, 100 mA", timer("NE555", 15.0, 0.1, false, 2), 2.5, "V");
    d.typical("TLC555", "high at 5 V, 1 mA", timer("TLC555", 5.0, 1e-3, true, 2), 4.8, "V", 4.1);
    d.typical("TLC555", "low at 5 V, 8 mA", timer("TLC555", 5.0, 8e-3, false, 2), 0.21, "V", no, 0.4);
    d.most("TLC555", "discharge pin at 5 V, 10 mA", timer("TLC555", 5.0, 0.01, false, 3), 0.5, "V");

    // Logic: how long a step takes to get through, with this much capacitance to charge; and the output with a load.
    const auto delay = [](const char* name, double supply, double farads) {
        double longest = 0.0;
        Rig    r;
        r.part(Is::Generator, {{"shape", 0.0}, {"low", 0.0}, {"high", supply}, {"hertz", 1e6}, {"duty", 50.0}, {"rise", 1e-9}, {"ohms", 1.0}}, {1, 0});
        r.model(Is::Not, name, {1, 2}, {{"volts", supply}}), r.capacitor(farads, 2, 0);
        r.build(2e-10);
        Edge in, out;
        r.run(1.9e-6, [&] { in.see(r.e.time(), r.v(1), 0.5 * supply), out.see(r.e.time(), r.v(2), 0.5 * supply); });
        for (const auto& [from, to] : {std::pair<const Edge&, const std::vector<double>&>{in, out.down}, {in, out.up}})
            for (double t : to) {
                double since = 1.0;
                for (const std::vector<double>* list : {&from.up, &from.down})
                    for (double u : *list)
                        if (u <= t) since = std::min(since, t - u);
                if (since < 1.0) longest = std::max(longest, since);
            }
        return longest;
    };
    const auto output = [](const char* name, double supply, double amps, bool high) {
        Rig r;
        r.model(Is::Not, name, {high ? 0 : 1, 2}, {{"volts", supply}}), r.volts(supply, 1);
        r.part(Is::CurrentSource, {{"amps", amps}}, high ? std::vector<int>{0, 2} : std::vector<int>{2, 0});
        r.rest();
        return r.v(2);
    };
    d.typical("74HC", "delay at 4.5 V, 50 pF", delay("74HC", 4.5, 50e-12), 9e-9, "s", no, 19e-9);
    d.typical("74HC", "high at 4.5 V, 4 mA", output("74HC", 4.5, 4e-3, true), 4.3, "V", 3.98);
    d.typical("74HC", "low at 4.5 V, 4 mA", output("74HC", 4.5, 4e-3, false), 0.17, "V", no, 0.26);
    d.between("74LVC", "delay at 3.3 V, 15 pF", delay("74LVC", 3.3, 15e-12), 0.7e-9, 3.3e-9, "s");
    d.between("74LVC", "delay at 3.3 V, 50 pF", delay("74LVC", 3.3, 50e-12), 1e-9, 4.2e-9, "s");
    d.least("74LVC", "high at 3 V, 24 mA", output("74LVC", 3.0, 0.024, true), 2.3, "V");
    d.most("74LVC", "low at 3 V, 24 mA", output("74LVC", 3.0, 0.024, false), 0.55, "V");
    d.typical("CD4000", "delay at 10 V, 50 pF", delay("CD4000", 10.0, 50e-12), 60e-9, "s");
    {
        Rig r;  // a Schmitt trigger: up and down again
        r.part(Is::Generator, {{"shape", 1.0}, {"low", 0.0}, {"high", 4.5}, {"hertz", 1e3}, {"duty", 50.0}, {"ohms", 1.0}}, {1, 0}), r.model(Is::Schmitt, "74HC", {1, 2}, {{"volts", 4.5}});
        r.build(1e-6);
        double up = 0.0, down = 0.0;
        bool   was = true;
        r.run(1.9e-3, [&] {
            const bool now = r.v(2) > 2.25;
            if (now != was) (now ? down : up) = r.v(1);
            was = now;
        });
        d.typical("74HC14", "switches going up, at 4.5 V", up, 2.5, "V", 1.55, 3.13), d.typical("74HC14", "switches going down, at 4.5 V", down, 1.6, "V", 0.9, 2.45), d.typical("74HC14", "hysteresis at 4.5 V", up - down, 0.9, "V", 0.4, 2.1);
    }
    d.report("Chips keep to their data sheets");
}

void testPowerSheets() {
    DataSheet    d;
    const double no = DataSheet::kNone;
    // Regulators {in, gnd, out}: the voltage at a load; what they need more than they give; their own current; where they stop.
    const auto regulator = [](const char* name, double in, double amps, double* own = nullptr) {
        Rig       r;
        const int k = r.model(Is::Regulator, name, {1, 0, 2}, {{"rise", 1e-3}});
        r.volts(in, 1), r.part(Is::CurrentSource, {{"amps", amps}}, {0, 2});
        r.rest();
        if (own) *own = -r.i(k, 1);
        return r.v(2);
    };
    const auto stops = [](const char* name, double in, double volts) {
        Rig       r;
        const int k = r.model(Is::Regulator, name, {1, 0, 2}, {{"rise", 1e-3}});
        r.volts(in, 1), r.volts(volts, 2);
        r.rest();
        return -r.i(k, 2);
    };
    // What it needs more than it gives: when its output is 0.1 V too low.
    const auto dropout = [&](const char* name, double volts, double amps) {
        double lo = volts - 0.1, hi = volts + 5.0;
        for (int k = 0; k < 30; ++k) (regulator(name, 0.5 * (lo + hi), amps) < volts - 0.1 ? lo : hi) = 0.5 * (lo + hi);
        return hi - regulator(name, hi, amps);
    };
    struct Row {
        const char* name;
        double      in, amps, least, most;               // V in front, A, V behind
        double      volts, load, dropTyp, dropMost;      // its dropout at this voltage and load
        double      idle, ownTyp, ownMost;               // A: load, own current
        double      limit, limitMost;                    // A
    };
    for (const Row& q : {Row{"7805", 10.0, 0.5, 4.8, 5.2, 5.0, 1.0, 2.0, no, 0.5, 4.2e-3, 8e-3, 2.2, no}, {"7812", 19.0, 0.5, 11.5, 12.5, 12.0, 1.0, 2.0, no, 0.5, 4.3e-3, 8e-3, 2.2, no}, {"LM317", 6.25, 0.01, 1.2, 1.3, no, no, no, no, 0.01, 50e-6, 100e-6, 2.2, no},
                         {"AMS1117-3.3", 5.0, 0.01, 3.267, 3.333, 3.3, 0.8, 1.2, 1.3, 0.01, 5e-3, 10e-3, 1.2, 1.5}, {"LP2950-5.0", 6.0, 1e-4, 4.975, 5.025, 5.0, 0.1, 0.38, 0.45, 1e-4, 75e-6, 120e-6, 0.16, 0.2}}) {
        double own = 0.0;
        d.between(q.name, "output at " + showValue(q.amps, "A", 2), regulator(q.name, q.in, q.amps, &own), q.least, q.most, "V");
        if (q.load != no) d.typical(q.name, "dropout at " + showValue(q.load, "A", 2), dropout(q.name, q.volts, q.load), q.dropTyp, "V", no, q.dropMost);
        regulator(q.name, q.in, q.idle, &own);
        d.typical(q.name, "own current", own, q.ownTyp, "A", no, q.ownMost);
        d.typical(q.name, "limit of its current", stops(q.name, q.in, 0.5 * (q.least + q.most) - 0.5), q.limit, "A", no, q.limitMost);
    }
    double loaded = 0.0;
    regulator("LP2950-5.0", 6.0, 0.1, &loaded);
    d.typical("LP2950-5.0", "own current at 100 mA", loaded, 8e-3, "A", no, 12e-3);
    // Motor drivers {IN1, IN2, EN, OUT1, OUT2, VM, GND}: what they keep for themselves.
    const auto loss = [](const char* name, double volts, double amps) {
        Rig r;
        r.model(Is::Bridge, name, {3, 0, 3, 1, 2, 4, 0}, {{"rise", 1e-3}}), r.volts(volts, 4), r.volts(3.3, 3), r.part(Is::CurrentSource, {{"amps", amps}}, {2, 1});
        r.rest();
        return volts - (r.v(1) - r.v(2));
    };
    d.typical("L298N", "lost at 1 A", loss("L298N", 42.0, 1.0), 2.55, "V", 1.8, 3.2);
    d.typical("L298N", "lost at 2 A", loss("L298N", 42.0, 2.0), 3.7, "V", no, 4.9);
    d.typical("L293D", "lost at 0.6 A", loss("L293D", 24.0, 0.6), 2.6, "V", no, 3.6);
    d.typical("DRV8833", "resistance at 5 V, 0.5 A", loss("DRV8833", 5.0, 0.5) / 0.5, 0.36, "\xCE\xA9");
    d.typical("TB6612FNG", "lost at 1 A", loss("TB6612FNG", 5.0, 1.0), 0.5, "V", no, 0.7);
    // The relay {A1, A2, COM, NO, NC}: its coil, where it pulls and lets go, how long that takes.
    {
        const char* const kName = "5 V, 10 A (SRD-05VDC)";
        Rig               r;
        const int         k = r.model(Is::Relay, kName, {1, 0, 2, 3, 4});
        r.part(Is::Generator, {{"shape", 1.0}, {"low", 0.0}, {"high", 5.0}, {"hertz", 0.25}, {"duty", 50.0}, {"ohms", 1e-3}}, {1, 0}), r.volts(5.0, 2), r.resistor(1e3, 3, 0), r.resistor(1e3, 4, 0);
        r.build(5e-4);
        double pulls = 0.0, lets = 0.0, ohms = 0.0;
        r.run(3.99, [&] {
            if (pulls == 0.0 && r.v(3) > 2.5) pulls = r.v(1);
            if (pulls > 0.0 && lets == 0.0 && r.e.time() > 2.0 && r.v(3) < 2.5) lets = r.v(1);
            if (r.v(1) > 4.99) ohms = r.v(1) / r.i(k);
        });
        d.between("SRD relay", "coil", ohms, 63.0, 77.0, "\xCE\xA9"), d.most("SRD relay", "pulls at", pulls, 0.75 * 5.0, "V"), d.least("SRD relay", "lets go at", lets, 0.1 * 5.0, "V");
        Rig       t;
        const int s = t.part(Is::Switch, {{"on", 1.0}, {"bounce", 0.0}}, {5, 1});
        t.model(Is::Relay, kName, {1, 0, 2, 3, 4}), t.volts(5.0, 5), t.volts(5.0, 2), t.resistor(1e3, 3, 0), t.resistor(1e3, 4, 0);
        t.build(5e-5);
        Edge open;
        t.run(0.05, [&] { open.see(t.e.time(), t.v(3), 2.5); });
        t.parts[static_cast<size_t>(s)].put("on", 0.0), t.e.device(s).set(t.parts[static_cast<size_t>(s)]), t.e.refresh();
        t.run(0.1, [&] { open.see(t.e.time(), t.v(3), 2.5); });
        d.most("SRD relay", "closes after", open.up.empty() ? 1.0 : open.up[0], 10e-3, "s"), d.most("SRD relay", "opens after", open.down.empty() ? 1.0 : open.down[0] - 0.05, 5e-3, "s");
    }
    d.report("Regulators, motor drivers and a relay keep to their data sheets");
}

// The pins of the mini-computers, measured by programs that run on them.
void testPinSheets() {
    DataSheet         d;
    const char* const kPython = "from gpiozero import LED, Button\nfrom time import sleep\nhigh = LED(17)\nhigh.on()\nlow = LED(24)\nlow.off()\nheld = Button(27)\nsees = Button(22)\nsays = LED(23)\n"
                                "while True:\n    if sees.is_pressed:\n        says.off()\n    else:\n        says.on()\n    sleep(0.0005)\n";
    const char* const kMicroPython  = "from machine import Pin\nfrom time import sleep_us\nPin(17, Pin.OUT).value(1)\nPin(18, Pin.OUT).value(0)\nheld = Pin(4, Pin.IN, Pin.PULL_UP)\nsees = Pin(22, Pin.IN)\nsays = Pin(21, Pin.OUT)\n"
                                "while True:\n    says.value(sees.value())\n    sleep_us(500)\n";
    const char* const kSketch = "void setup() {\n  pinMode(4, OUTPUT); digitalWrite(4, HIGH);\n  pinMode(5, OUTPUT); digitalWrite(5, LOW);\n  pinMode(6, INPUT_PULLUP);\n  pinMode(7, INPUT);\n  pinMode(8, OUTPUT);\n}\n"
                                "void loop() {\n  digitalWrite(8, digitalRead(7));\n  delayMicroseconds(500);\n}\n";
    struct Row {
        Is          is;
        const char* program;
        int         high, low, held, sees, says;
        double      amps, least, most;                  // a pin with this load: high at least, low at most
        double      ohmsLeast, ohmsTyp, ohmsMost;       // its pull-up
        double      below, above;                       // surely low, surely high
    };
    const double no = DataSheet::kNone;
    for (const Row& b : {Row{Is::Pi5, kPython, 17, 24, 27, 22, 23, no, no, no, 37e3, 53e3, 86e3, 0.8, 2.0}, {Is::Pi4, kPython, 17, 24, 27, 22, 23, no, no, no, 33e3, 47e3, 73e3, 0.8, 2.0}, {Is::PiZero, kPython, 17, 24, 27, 22, 23, no, no, no, 50e3, no, 65e3, 0.9, 1.6},
                         {Is::Pico, kMicroPython, 17, 18, 4, 22, 21, 4e-3, 2.62, 0.5, 50e3, no, 80e3, 0.8, 2.0}, {Is::Uno, kSketch, 4, 5, 6, 7, 8, 0.02, 4.1, 0.9, 20e3, no, 50e3, 1.5, 3.0}, {Is::Nano, kSketch, 4, 5, 6, 7, 8, 0.02, 4.1, 0.9, 20e3, no, 50e3, 1.5, 3.0},
                         {Is::Esp32, kMicroPython, 17, 18, 4, 22, 21, no, no, no, no, 45e3, no, 0.25 * 3.3, 0.75 * 3.3}}) {
        const Board& at = boardOf(b.is);
        Rig          r;
        const int    k = r.board(b.is, b.program, {{b.high, 1}, {b.low, 2}, {b.held, 3}, {b.sees, 4}, {b.says, 5}}, 0, 0, 0, {{"boot", 0.0}});
        if (b.amps != no) r.part(Is::CurrentSource, {{"amps", b.amps}}, {0, 1}), r.part(Is::CurrentSource, {{"amps", b.amps}}, {2, 0});
        const int zero = r.volts(0.0, 3);
        r.part(Is::Generator, {{"shape", 1.0}, {"low", 0.0}, {"high", at.logic}, {"hertz", 2.0}, {"duty", 50.0}, {"ohms", 1.0}}, {4, 0});
        r.build(1e-3);
        double rises = 0.0, falls = 0.0;
        bool   was = false;
        r.run(0.99, [&] {
            const bool now = r.v(5) > 0.5 * at.logic;
            if (now != was && r.e.time() > 0.45) (now ? rises : falls) = r.v(4);
            was = now;
        });
        if (!r.pc(k).mistake().text.empty()) d.most(at.name, r.pc(k).mistake().text, 1.0, 0.0, "");
        if (b.amps != no) d.least(at.name, "high pin with " + showValue(b.amps, "A", 2), r.v(1), b.least, "V"), d.most(at.name, "low pin with " + showValue(b.amps, "A", 2), r.v(2), b.most, "V");
        d.row(at.name, "pull-up", at.logic / std::fabs(r.i(zero, 0)), b.ohmsLeast, b.ohmsTyp, b.ohmsMost, "\xCE\xA9");
        d.most(at.name, "input: high from", rises, b.above, "V"), d.least(at.name, "input: low from", falls, b.below, "V");
    }
    d.report("The pins of the mini-computers keep to their data sheets");
}

// ---- Every part --------------------------------------------------------------------------------------------------------------------------------
// The values that resistors are sold with: E24, as IEC 60063 lists them.
void testSoldValues() {
    const int   list[] = {100, 110, 120, 130, 150, 160, 180, 200, 220, 240, 270, 300, 330, 360, 390, 430, 470, 510, 560, 620, 680, 750, 820, 910};
    std::string bad;
    double      v = 1e-3;
    int         steps = 0;
    for (int e = -3; e < 7; ++e)
        for (int m : list) {
            const double is = std::atof(say("%de%d", m, e - 2).c_str());
            if (v != is) bad += say(" %g for %g;", v, is);
            if (steps && stepE24(stepE24(v, -1), 1) != v) bad += say(" not back at %g;", v);
            v = stepE24(is, 1), ++steps;
        }
    for (int i = 0; i < 4000; ++i) {
        const double x = std::pow(10.0, -3.0 + i * 0.0025), near_ = nearestE24(x), up = stepE24(x, 1), down = stepE24(x, -1);
        if (stepE24(near_, 0) != near_ || !(up > x) || !(down < x) || (near_ != up && near_ != down && near_ != x && std::fabs(near_ / x - 1.0) > 1e-9)) bad += say(" %g: %g %g %g;", x, down, near_, up);
        if (std::fabs(std::log(near_ / x)) > std::min(std::fabs(std::log(up / x)), std::fabs(std::log(down / x))) + 1e-12) bad += say(" %g is not nearest to %g;", near_, x);
    }
    result(bad.empty() && stepE24(4700.0, 1) == 5100.0 && stepE24(5000.0, 1) == 5100.0 && stepE24(5000.0, -1) == 4700.0 && stepE24(1000.0, -48) == 10.0,
           "Sold values: E24 step by step, up and down, over ten decades", bad.empty() ? say("%d values", steps) : bad.substr(0, 300));
}

// Parts are found by the words that people use for them.
void testSearch() {
    const struct {
        const char* words;
        Is          first;
        int         most;  // so many may be found at all
    } kTries[] = {{"tft", Is::Tft, 1}, {"led strip", Is::Strip, 2}, {"NeoPixel", Is::Strip, 3}, {"gyro", Is::Motion, 1}, {"7-segment", Is::Digits8, 2}, {"adc", Is::Adc, 2}, {"2N3904", Is::Npn, 1}, {"humidity", Is::Climate, 2},
                  {"dht11", Is::Damp, 1}, {"eeprom", Is::Memory, 1}, {"ring led", Is::Ring, 1}, {"  raspberry   pi ", Is::Pi5, 40}, {"satellite", Is::Gps, 1}, {"oled", Is::Oled, 1},
                  {"keypad", Is::Keypad, 2}, {"rotary encoder", Is::Encoder, 2}, {"KY-040", Is::Encoder, 1}, {"joystick", Is::Joystick, 2}, {"motion sensor", Is::Pir, 3}, {"HC-SR501", Is::Pir, 1},
                  {"28BYJ-48", Is::GearStepper, 2}, {"ULN2003", Is::Uln2003, 2}, {"NEMA 17", Is::Stepper, 2}, {"stepper driver", Is::Stepper, 3}, {"A4988", Is::A4988, 2}, {"rgb led", Is::Rgb, 4}, {"KY-016", Is::Rgb, 1},
                  {"1602", Is::TextLcd, 2}, {"1602A", Is::Lcd16, 2}, {"16 pins", Is::Lcd16, 4}, {"HD44780", Is::Lcd16, 3}, {"LiquidCrystal", Is::Lcd16, 3}, {"lcd", Is::Lcd16, 3}, {"knob", Is::Pot, 2}, {"resistor", Is::Resistor, 40}, {"h-bridge", Is::Bridge, 2},
                  {"sd card", Is::SdCard, 1}, {"microSD", Is::SdCard, 1}, {"micro sd card", Is::SdCard, 1}, {"fat32", Is::SdCard, 1}, {"tf card", Is::SdCard, 1}, {"data logger", Is::SdCard, 2},
                  {"remote control", Is::Remote, 2}, {"tv", Is::Remote, 1}, {"ir receiver", Is::Infrared, 3}, {"vs1838b", Is::Infrared, 1}, {"KY-022", Is::Infrared, 1}, {"tsop", Is::Infrared, 1}, {"38 khz", Is::Infrared, 1}};
    std::string bad;
    for (const auto& t : kTries) {
        const std::vector<Is> found = findKinds(t.words);
        if (found.empty() || found.front() != t.first || static_cast<int>(found.size()) > t.most) bad += say(" '%s': %d, the first is %s;", t.words, static_cast<int>(found.size()), found.empty() ? "none" : kindOf(found.front()).name);
    }
    for (int i = 0; i < kKinds; ++i) {  // each by its own name
        const Kind&           k     = kindOf(static_cast<Is>(i));
        const std::vector<Is> found = findKinds(k.name);
        if (std::find(found.begin(), found.end(), k.is) == found.end()) bad += std::string(" '") + k.name + "' does not find itself;";
    }
    for (const char* nothing : {"", "   ", "zzz", "led zzz"})
        if (!findKinds(nothing).empty()) bad += std::string(" '") + nothing + "' finds something;";
    result(bad.empty(), "Parts are found by everyday words", bad.empty() ? say("%d words, and all %d names", static_cast<int>(std::size(kTries)), kKinds) : bad.substr(1));
}

void testCatalogue() {
    int         made = 0, wrong = 0;
    std::string which;
    auto        bad = [&](const std::string& what) { ++wrong, which += (which.empty() ? "" : "; ") + what; };
    for (int i = 0; i < kKinds; ++i) {
        const Kind& k = kindOf(static_cast<Is>(i));
        if (k.is != static_cast<Is>(i)) bad(std::string(k.name) + " is not in its place");
        if (kindNamed(k.key) != &k) bad(std::string(k.key) + " is not found by its name");
        std::vector<std::string> names{""};
        for (const Model& m : k.models) names.push_back(m.name);
        for (const std::string& name : names) {
            Part p = makePart(k.is);
            if (!name.empty() && !applyModel(p, name)) bad(name + " is not found");
            for (size_t f = 0; f < k.fields.size(); ++f) {
                const Field& d = k.fields[f];
                if (!(p.v[f] >= d.lo * (1.0 - 1e-9) - 1e-15 && p.v[f] <= d.hi * (1.0 + 1e-9)) && !(d.scale == sLogZero && p.v[f] == 0.0)) bad(std::string(k.name) + " " + name + ": " + d.key + " is out of its range");
                if (k.field(d.key) != static_cast<int>(f)) bad(std::string(k.name) + " has two values '" + d.key + "'");
            }
            for (const auto& m : k.models)
                for (const auto& [key, value] : m.values)
                    if (k.field(key) < 0 || !std::isfinite(value)) bad(std::string(m.name) + " has no value '" + key + "'");
            // Switched on by itself, with a kilohm from every pin to a supply or to ground.
            Rig                     r;
            std::unique_ptr<Device> d = makeDevice(p);
            if (!d) continue;
            std::vector<int> at;
            for (size_t n = 0; n < k.pins.size(); ++n) at.push_back(static_cast<int>(n) + 2);
            r.volts(3.0, 1);
            r.add(p, at);
            for (size_t n = 0; n < k.pins.size(); ++n) r.resistor(1000.0 + 10.0 * static_cast<double>(n), at[n], n % 2 ? 0 : 1);
            r.build(1e-4);
            bool ok = r.run(1e-3) && std::fabs(r.power()) < 1e-3 && r.e.residual() < 1e-6;
            for (int n = 1; n <= r.nets; ++n) ok = ok && std::isfinite(r.v(n));
            if (!ok) bad(std::string(k.name) + " " + name + " does not run: " + r.e.error());
            if (!isBoard(k.is) && !r.rest()) bad(std::string(k.name) + " " + name + " finds no rest: " + r.e.error());
            ++made;
        }
    }
    result(wrong == 0 && made > 100, "Every part and every named component runs", say("%d of them", made) + (which.empty() ? "" : "; " + which));
}

// Parts thrown together at random: Kirchhoff's laws hold, and nothing gets stuck. With 'all', every kind of part is among them but
// the computers and the two ideal amplifiers (which can ask for the impossible); chips that feed their own inputs may then swing
// within nanoseconds, so each circuit gets so many steps, not so long.
void testRandom(int seed, bool all) {
    std::mt19937 rng(static_cast<unsigned>(seed));
    auto         below = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    int          stuck = 0, runs = 0;
    double       worst = 0.0, power = 0.0;
    std::string  which;
    const Is     two[] = {Is::Resistor, Is::Resistor, Is::Capacitor, Is::Inductor, Is::Diode, Is::Led, Is::Zener, Is::Lamp, Is::Motor, Is::Electrolytic, Is::Switch, Is::Fuse};
    const Is     three[] = {Is::Npn, Is::Pnp, Is::Nmos, Is::Pmos, Is::Pot, Is::Regulator, Is::Rgb};
    const int    first = static_cast<int>(Is::Resistor), kinds = static_cast<int>(Is::Line) - first + 1;
    for (int round = 0; round < (all ? 60 : 25); ++round) {
        Rig       r;
        const int n = 3 + below(8);
        std::string made;
        for (int s = 0; s < 1 + below(2); ++s) {
            const int a = 1 + below(n), b = below(n + 1);
            if (a == b) continue;
            if (below(2)) r.part(Is::Battery, {}, {a, b}), made += "battery ";
            else r.part(Is::Generator, {{"shape", below(4)}, {"hertz", std::pow(10.0, 1 + below(4))}, {"low", -5.0}}, {a, b}), made += "generator ";
        }
        for (int k = 0; k < 5 + below(20); ++k) {
            const Is is = all ? static_cast<Is>(first + below(kinds)) : below(3) ? two[below(12)] : three[below(7)];
            if (is == Is::VoltageGain || is == Is::CurrentGain) continue;
            Part     p  = makePart(is);
            const Kind& kind = p.kind();
            if (!kind.models.empty()) applyModel(p, kind.models[static_cast<size_t>(below(static_cast<int>(kind.models.size())))].name);
            if (is == Is::Resistor) p.put("ohms", std::pow(10.0, below(7))), p.put("watts", 100.0);
            if (is == Is::Switch) p.put("on", below(2));
            if (all && is == Is::Electrolytic) p.put("farads", std::min(1e-3, p.get("farads")));  // (the last digit of a farad's charge is a milliampere within picoseconds)
            std::vector<int> at;
            for (size_t j = 0; j < kind.pins.size(); ++j) at.push_back(below(n + 1));
            r.add(p, at);
            made += std::string(kind.key) + " ";
        }
        r.nets = n;
        r.build(1e-4);
        ++runs;
        bool ok = true;
        for (int step = 0; ok && r.e.time() < 5e-3 && (!all || step < 600); ++step) {
            ok = r.e.step(5e-3);
            double flows = 1.0, moves = 1.0;  // (measured by what flows, from an ampere and a watt on)
            for (int k = 0; k < r.e.count(); ++k)
                for (size_t j = 0; j < r.parts[static_cast<size_t>(k)].kind().pins.size(); ++j) {
                    const double i = r.i(k, static_cast<int>(j));
                    flows = std::max(flows, std::fabs(i)), moves = std::max(moves, std::fabs(i * r.v(r.e.net(k, static_cast<int>(j)))));
                }
            worst = std::max(worst, r.e.residual() / flows), power = std::max(power, std::fabs(r.power()) / moves);
        }
        if (!ok) ++stuck, which = say("%s at %.3g s of: ", r.e.error().c_str(), r.e.time()) + made;
    }
    result(stuck == 0 && worst < 1e-4 && power < 1e-3, all ? "So do random circuits of every kind of part" : "Random circuits run, and Kirchhoff's laws hold in them",
           say("%d circuits, %d got stuck; currents add up to %.1g A, powers to %.1g W", runs, stuck, worst, power) + (which.empty() ? "" : "; " + which));
}

// Computers with busy programs, their pins on nets full of parts thrown together at random: some are shorted, some fed with mains
// voltage. They may burn, but the circuit goes on, and Kirchhoff's laws hold.
void testRandomBoards(int seed) {
    std::mt19937 rng(static_cast<unsigned>(seed));
    auto         below = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    int          stuck = 0, runs = 0, burnt = 0, stopped = 0;
    double       worst = 0.0, power = 0.0;
    std::string  which;
    const Is     mix[] = {Is::Resistor, Is::Resistor, Is::Resistor, Is::Capacitor, Is::Led, Is::Led, Is::Button, Is::Pot, Is::Npn, Is::Nmos, Is::Motor, Is::Servo, Is::Buzzer, Is::Relay, Is::Ultrasonic,
                          Is::OpAmp, Is::Bridge, Is::Adc, Is::Regulator, Is::Schmitt, Is::Diode, Is::Zener, Is::Thermistor, Is::Speaker, Is::Inductor, Is::Timer,
                          Is::Keypad, Is::Encoder, Is::Joystick, Is::Pir, Is::GearStepper, Is::Uln2003, Is::Stepper, Is::A4988, Is::Rgb, Is::Lcd16, Is::SdCard, Is::Infrared, Is::Remote};
    const int kinds = static_cast<int>(sizeof mix / sizeof mix[0]);
    for (int round = 0; round < 30; ++round) {
        Rig         r;
        const int   n = 4 + below(6);
        std::string made;
        for (int s = below(3); s > 0; --s) {
            const int a = 1 + below(n), b = below(n + 1);
            if (a == b) continue;
            if (below(3)) r.part(Is::Battery, {}, {a, b}), made += "battery ";
            else r.part(Is::Sine, {{"volts", below(4) ? 5.0 : 325.0}, {"hertz", 50.0}}, {a, b}), made += "sine ";
        }
        std::vector<int> computers;
        for (int c = 0; c < 1 + below(2); ++c) {
            const Board&     b = boards()[static_cast<size_t>(below(static_cast<int>(boards().size())))];
            std::vector<int> free, outs, ins, tuned;
            for (const HeaderPin& p : b.pins)
                if (p.foot == Foot::Gpio && p.gpio >= 0) free.push_back(p.gpio);
            std::map<int, int> joined;
            for (int k = 0; k < 3 + below(6); ++k) {
                const int g = free[static_cast<size_t>(below(static_cast<int>(free.size())))];
                if (joined.count(g)) continue;
                joined[g] = 1 + below(n);
                const bool only = std::count(b.inputs.begin(), b.inputs.end(), g) > 0, can = b.pwm.empty() || std::count(b.pwm.begin(), b.pwm.end(), g) > 0;
                (only || !below(3) ? ins : can && !below(3) ? tuned : outs).push_back(g);
            }
            const Language language = b.both && below(2) ? Language::Arduino : b.language;
            auto           list = [](const std::vector<int>& v) {
                std::string s;
                for (int g : v) s += (s.empty() ? "" : ", ") + std::to_string(g);
                return s;
            };
            std::string program;
            if (language == Language::Python) {
                program = "import RPi.GPIO as GPIO, time\nGPIO.setmode(GPIO.BCM)\nouts = [" + list(outs) + "]\nins = [" + list(ins) + "]\ntuned = [" + list(tuned) + "]\n"
                          "for p in outs: GPIO.setup(p, GPIO.OUT)\nfor p in ins: GPIO.setup(p, GPIO.IN, pull_up_down=GPIO.PUD_UP)\nfor p in tuned:\n    GPIO.setup(p, GPIO.OUT)\n    GPIO.PWM(p, 2000).start(30)\n"
                          "n = 0\nwhile True:\n    for i, p in enumerate(outs): GPIO.output(p, (n >> i) & 1)\n    n += 1 + sum(GPIO.input(p) for p in ins)\n    time.sleep(0.0002)\n";
            } else if (language == Language::MicroPython) {
                program = "from machine import Pin, PWM\nimport time\nouts = [Pin(p, Pin.OUT) for p in [" + list(outs) + "]]\nins = [Pin(p, Pin.IN) for p in [" + list(ins) + "]]\ntuned = [PWM(Pin(p)) for p in [" + list(tuned) + "]]\n"
                          "for p in tuned:\n    p.freq(2000)\n    p.duty_u16(20000)\n"
                          "n = 0\nwhile True:\n    for i, p in enumerate(outs): p.value((n >> i) & 1)\n    n += 1 + sum(p.value() for p in ins)\n    time.sleep_us(200)\n";
            } else {
                program = "void setup() {\n";
                for (int g : outs) program += "  pinMode(" + std::to_string(g) + ", OUTPUT);\n";
                for (int g : ins) program += "  pinMode(" + std::to_string(g) + ", " + (std::count(b.inputs.begin(), b.inputs.end(), g) ? "INPUT" : "INPUT_PULLUP") + ");\n";
                for (int g : tuned) program += "  analogWrite(" + std::to_string(g) + ", 80);\n";
                program += "}\nint n = 0;\nvoid loop() {\n";
                int bit = 0;
                for (int g : outs) program += "  digitalWrite(" + std::to_string(g) + ", (n >> " + std::to_string(bit++) + ") & 1);\n";
                program += "  n++;\n";
                for (int g : ins) program += "  n += digitalRead(" + std::to_string(g) + ");\n";
                program += "  delayMicroseconds(200);\n}\n";
            }
            Values v = {{"boot", 0.0}, {"usb", static_cast<double>(below(4) > 0)}};
            if (b.both) v.push_back({"language", language == Language::Arduino ? 1.0 : 0.0});
            computers.push_back(r.board(b.is, program, joined, below(5) ? 0 : 1 + below(n), below(3) ? 0 : 1 + below(n), below(3) ? 0 : 1 + below(n), v));
            made += std::string(b.key) + " ";
        }
        for (int k = 0; k < 4 + below(10); ++k) {
            const Is    is = mix[below(kinds)];
            Part        p  = makePart(is);
            const Kind& kind = p.kind();
            if (!kind.models.empty()) applyModel(p, kind.models[static_cast<size_t>(below(static_cast<int>(kind.models.size())))].name);
            if (is == Is::Resistor) p.put("ohms", std::pow(10.0, 1 + below(5)));
            if (is == Is::Button) p.pressed = below(2) != 0;
            std::vector<int> at;
            for (size_t j = 0; j < kind.pins.size(); ++j) at.push_back(below(n + 1));
            r.add(p, at);
            made += std::string(kind.key) + " ";
        }
        r.nets = std::max(r.nets, n);
        r.build(1e-4);
        ++runs;
        bool ok = true;
        for (int step = 0; ok && r.e.time() < 10e-3 && step < 1500; ++step) {
            ok = r.e.step(10e-3);
            double flows = 1.0, moves = 1.0;
            for (int k = 0; k < r.e.count(); ++k)
                for (int j = 0; j < r.e.device(k).pins; ++j) flows = std::max(flows, std::fabs(r.i(k, j))), moves = std::max(moves, std::fabs(r.i(k, j) * r.v(r.e.net(k, j))));
            worst = std::max(worst, r.e.residual() / flows), power = std::max(power, std::fabs(r.power()) / moves);
        }
        if (!ok) ++stuck, which = say("%s at %.3g s of: ", r.e.error().c_str(), r.e.time()) + made;
        for (int k : computers) {
            burnt += r.e.device(k).burnt;
            const ScriptError& mistake = r.pc(k).program().mistake();
            if (!mistake.text.empty() || r.pc(k).program().over()) ++stopped, which += "; line " + std::to_string(mistake.line) + ": " + mistake.text;
        }
    }
    result(stuck == 0 && stopped == 0 && worst < 1e-4 && power < 1e-3, "Computers in random company",
           say("%d circuits, %d got stuck, %d programs failed, %d computers burnt; currents add up to %.1g A, powers to %.1g W", runs, stuck, stopped, burnt, worst, power) + (which.empty() ? "" : "; " + which));
}

// ---- The sheet, and circuits that run on it --------------------------------------------------------------------------------------------
int placeOf(const Sheet& s, const char* name) {
    const int i = s.named(name);
    if (i < 0) result(false, "A part is missing", name);
    return std::max(0, i);
}
Part& partOf(Sheet& s, const char* name) { return s.parts[static_cast<size_t>(placeOf(s, name))]; }
// A ready circuit, with the file that its computer needs (from the current folder, as the app takes it from its own).
Sheet opened(const Example& e, bool* complete = nullptr) {
    Sheet         s = e.make();
    std::ifstream f;
    if (e.brings) f.open(e.brings, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    if (complete) *complete = !e.brings || !bytes.empty();
    if (!bytes.empty())
        for (Part& p : s.parts)
            if (isBoard(p.is)) p.files.put(e.brings, bytes);
    return s;
}
int   traceOf(const Live& l, const char* name) {
    for (int k = 0; k < Record::kMost; ++k)
        if (l.channels()[static_cast<size_t>(k)].part && l.channels()[static_cast<size_t>(k)].name == name) return k;
    result(false, "A trace is missing", name);
    return 0;
}
Record::Figures figuresOf(const Live& l, const char* name, double last) { return l.record.figures(traceOf(l, name), l.time() - last, l.time()); }

// Random parts, joined at random by the router: what is connected must be what was joined, and stay so when parts are moved.
void testSheets() {
    std::mt19937 rng(3);
    auto         below = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    const Is     some[] = {Is::Resistor, Is::Capacitor, Is::Npn, Is::OpAmp, Is::Battery, Is::Timer, Is::Pico, Is::Led, Is::Rgb};
    int          wrong = 0, moved = 0, lost = 0, files = 0, turned = 0, copies = 0;
    const int    rounds = 300;
    for (int round = 0; round < rounds; ++round) {
        Sheet s;
        for (int i = 0, n = 6 + below(8); i < n; ++i)
            for (int t = 0; t < 60; ++t) {
                Part p = makePart(some[below(9)], {below(70), below(45)});
                p.turn = below(4), p.flip = below(2) != 0;
                Rect a = s.box(p);
                a.x0 -= 3, a.y0 -= 3, a.x1 += 3, a.y1 += 3;
                if (std::any_of(s.parts.begin(), s.parts.end(), [&](const Part& o) { return s.box(o).meets(a); })) continue;
                s.add(p);
                break;
            }
        std::vector<std::pair<size_t, size_t>> pins;
        for (size_t i = 0; i < s.parts.size(); ++i)
            for (size_t k = 0; k < s.parts[i].kind().pins.size(); ++k) pins.push_back({i, k});
        std::vector<int> group(pins.size());
        for (size_t i = 0; i < pins.size(); ++i) group[i] = static_cast<int>(i);
        for (int w = 0; w < 14; ++w) {
            const size_t a = static_cast<size_t>(below(static_cast<int>(pins.size()))), b = static_cast<size_t>(below(static_cast<int>(pins.size())));
            const Router r(s);
            const auto   way = r.path(s.parts[pins[a].first].pin(static_cast<int>(pins[a].second)), s.parts[pins[b].first].pin(static_cast<int>(pins[b].second)));
            if (a == b || r.cost(way) > 60.0) continue;  // (no decent way: it would have to touch something)
            s.join(way), s.tidy();
            const int from = group[b], to = group[a];
            std::replace(group.begin(), group.end(), from, to);
        }
        auto fits = [&](const Sheet& z) {
            const Nets n = z.nets();
            for (size_t i = 0; i < pins.size(); ++i)
                for (size_t j = 0; j < i; ++j)
                    if ((group[i] == group[j]) != (n.pins[pins[i].first][pins[i].second] == n.pins[pins[j].first][pins[j].second])) return false;
            return true;
        };
        if (!fits(s)) {
            ++wrong;
            continue;
        }
        std::set<int> all;
        for (const Part& p : s.parts) all.insert(p.id);
        for (const Wire& w : s.wires) all.insert(w.id);
        Sheet z = s;
        z.turn(all, 1 + below(3)), z.mirror(all), z.move(all, below(9) - 4, below(9) - 4);
        if (!fits(z)) ++turned;
        Sheet       again;
        std::string error;
        if (!again.load(s.save(), error) || again.save() != s.save() || !fits(again)) ++files;
        std::set<int> fresh;
        if (!again.paste(s.save(all), 100, 0, fresh, error) || !fits(again) || again.parts.size() != 2 * s.parts.size() || again.nets().count + 1 < 2 * s.nets().count) ++copies;
        // One part moves: unless it lands on something, its wires follow and nothing else gets connected.
        z = s;
        Part& p = z.parts[static_cast<size_t>(below(static_cast<int>(z.parts.size())))];
        const int id = p.id, dx = below(9) - 4, dy = below(9) - 4;
        p.at.x += dx, p.at.y += dy;
        Rect body = z.box(p);
        body.x0 -= 2, body.y0 -= 2, body.x1 += 2, body.y1 += 2;
        bool clash = std::any_of(z.parts.begin(), z.parts.end(), [&](const Part& o) { return o.id != id && z.box(o).meets(body); });
        for (size_t k = 0; k < p.kind().pins.size(); ++k)
            for (const Wire& w : z.wires)
                for (size_t j = 0; j + 1 < w.pts.size(); ++j) {
                    const Spot at = p.pin(static_cast<int>(k)), a = w.pts[j], b = w.pts[j + 1];
                    if (at.x >= std::min(a.x, b.x) && at.x <= std::max(a.x, b.x) && at.y >= std::min(a.y, b.y) && at.y <= std::max(a.y, b.y)) clash = true;
                }
        if (clash) continue;
        z = s;
        z.move({id}, dx, dy);
        ++moved;
        if (!fits(z)) ++lost;
    }
    {   // A file written by hand may name a type alone, or with some values of its own, before or after it
        Sheet             s;
        std::string       error;
        const char* const by = "circuit lab 1\npart npn Q1 0,0\n  model BC547B\npart npn Q2 10,0\n  values beta=200\n  model BC547B\npart npn Q3 20,0\n  model BC547B\n  values beta=200\npart npn Q4 30,0\n";
        const auto        is = [&](const char* name, double beta, double volts) { return off(partOf(s, name).get("beta"), beta) < 1e-9 && off(partOf(s, name).get("volts"), volts) < 1e-9; };
        if (!s.load(by, error) || !is("Q1", 345.0, 45.0) || !is("Q2", 200.0, 45.0) || !is("Q3", 200.0, 45.0) || !is("Q4", 416.4, 40.0)) ++files;
    }
    result(wrong == 0 && lost == 0 && files == 0 && turned == 0 && copies == 0 && moved > 100, "Drawing: random parts and wires are connected as they were joined",
           say("%d sheets, %d wrong; %d parts moved, %d lost a connection; turned, mirrored and moved as a whole: %d wrong; files %d, copies %d wrong", rounds, wrong, moved, lost, turned, files, copies));

    // What is connected and what is not.
    Draft d("", "");
    d.put(Is::Resistor, "R1", 0, 0), d.put(Is::Resistor, "R2", 0, 4), d.put(Is::Resistor, "R3", 10, 2, 1), d.put(Is::Resistor, "R4", 20, 0), d.put(Is::Resistor, "R5", 20, 4), d.put(Is::Not, "U1", 30, 0);
    d.wire("R1.2 6,0"), d.wire("4,-3 4,3"), d.wire("R2.2 4,4 4,3"), d.label("bus", 6, 0), d.label("BUS", 18, 0, true), d.label("gnd", 18, 4, true);
    const Sheet s = d.done();
    const Nets  n = s.nets();
    auto        net = [&](const char* part, size_t pin) { return n.pins[static_cast<size_t>(placeOf(s, part))][pin]; };
    Sheet       t   = s;
    Part        in  = makePart(Is::Resistor, {4, 1});
    in.name = "R9", in.turn = 1;
    const int   id = t.parts[static_cast<size_t>(t.add(in))].id;
    const bool  put = t.insert(id);
    t.tidy();
    const Nets  m = t.nets();
    const auto  nine = static_cast<size_t>(placeOf(t, "R9"));
    Draft       g("", "");
    g.put(Is::Not, "U1", 0, 0), g.put(Is::Not, "U2", 6, 0), g.wire("U1.out U2.a");
    const Sheet gates = g.done();
    result(net("R1", 1) != net("R2", 1) && net("R1", 1) == net("R4", 0) && net("R5", 0) == 0 && put && m.pins[nine][0] != m.pins[nine][1] && m.pins[nine][1] == m.pins[static_cast<size_t>(placeOf(t, "R2"))][1] && gates.nets().pins[0][1] > 0,
           "Drawing: wires that cross are apart, labels join, a part takes a wire's place", say("%d nets; %s", n.count, valueOf(s.parts[0]).c_str()));
}

// Random circuits are changed while they run: they must go on, and Kirchhoff's law must hold in every corner of every wire.
void testLive(int seeds, int from) {
    const Is some[] = {Is::Resistor, Is::Capacitor, Is::Npn, Is::OpAmp, Is::Battery, Is::Timer, Is::Led, Is::Rgb, Is::Diode, Is::Inductor, Is::Nmos, Is::Sine, Is::Nand, Is::Motor, Is::Uno, Is::Relay, Is::Ground, Is::Label, Is::Switch, Is::Generator, Is::Probe,
                       Is::Encoder, Is::Joystick, Is::Stepper, Is::Uln2003, Is::Lcd16, Is::SdCard, Is::Infrared, Is::Remote};
    int      stopped = 0, rounds = 0, corners = 0;
    double   worst = 0.0;
    std::string words;
    for (int seed = from; seed < from + seeds; ++seed) {
        std::mt19937 rng(static_cast<unsigned>(seed));
        auto         below = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
        Sheet        q;
        Live         v;
        v.window(0.01);
        auto grow = [&] {
            for (int t = 0; t < 60; ++t) {
                Part p = makePart(some[below(static_cast<int>(std::size(some)))], {below(60), below(40)});
                if (p.is == Is::Label) p.text = below(2) ? "A" : "B";
                p.turn = below(4);
                Rect a = q.box(p);
                a.x0 -= 2, a.y0 -= 2, a.x1 += 2, a.y1 += 2;
                if (std::any_of(q.parts.begin(), q.parts.end(), [&](const Part& o) { return q.box(o).meets(a); })) continue;
                q.add(p), q.tidy();
                return;
            }
        };
        auto any  = [&] { return static_cast<size_t>(below(static_cast<int>(q.parts.size()))); };
        auto wire = [&] {
            const Part &a = q.parts[any()], &b = q.parts[any()];
            if (a.kind().pins.empty() || b.kind().pins.empty()) return;  // (a remote control has none)
            q.join(Router(q).path(a.pin(below(static_cast<int>(a.kind().pins.size()))), b.pin(below(static_cast<int>(b.kind().pins.size()))))), q.tidy();
        };
        for (int i = 0; i < 8; ++i) grow();
        for (int i = 0; i < 12; ++i) wire();
        v.update(q);
        for (int k = 0; k < 20; ++k) {
            const long long before = v.engine() ? v.engine()->steps() : 0;
            for (int n = 0; n < 50 && v.engine() && v.engine()->steps() < before + 4000; ++n) v.run(2e-5, kPatience);  // (some of them swing at many MHz)
            ++rounds;
            if (!v.error().empty()) {
                ++stopped, words = say("sheet %d: ", seed) + v.error();
                break;
            }
            v.measureWires();
            for (int net = 1; net <= v.nets().count; ++net) {
                std::map<Spot, double> sum;
                bool                   named = false;
                for (size_t i = 0; i < q.parts.size(); ++i)
                    for (size_t p = 0; p < q.parts[i].kind().pins.size(); ++p) {
                        if (v.nets().pins[i][p] != net) continue;
                        sum[q.parts[i].pin(static_cast<int>(p))] += v.amps(static_cast<int>(i), static_cast<int>(p));
                        named = named || q.parts[i].is == Is::Label;
                    }
                for (size_t w = 0; w < q.wires.size(); ++w)
                    if (v.nets().wires[w] == net) sum[q.wires[w].pts.front()] += v.wireAmps(static_cast<int>(w)), sum[q.wires[w].pts.back()] -= v.wireAmps(static_cast<int>(w));
                if (named || std::fabs(v.net(net)) > 1000.0) continue;  // (what flows through the air is not in the wires)
                for (const auto& [at, amps] : sum) ++corners, worst = std::max(worst, std::fabs(amps));
            }
            switch (below(6)) {
                case 0: grow(); break;
                case 1: wire(); break;
                case 2:
                    if (q.parts.size() > 4) q.erase({q.parts[any()].id});
                    break;
                case 3:
                    if (!q.wires.empty()) q.erase({q.wires[static_cast<size_t>(below(static_cast<int>(q.wires.size())))].id});
                    break;
                case 4: q.move({q.parts[any()].id}, below(7) - 3, below(7) - 3); break;
                default: {
                    Part& p = q.parts[any()];
                    if (p.v.empty()) break;
                    const size_t f = static_cast<size_t>(below(static_cast<int>(p.v.size())));
                    const Field& d = p.kind().fields[f];
                    if (d.main) p.v[f] = d.scale == sLog ? d.lo * std::pow(d.hi / d.lo, below(100) / 99.0) : d.scale == sChoice ? below(2) : d.lo + (d.hi - d.lo) * below(100) / 99.0;
                }
            }
            v.update(q);
        }
    }
    result(stopped == 0 && worst < 1e-2, "Changing random circuits while they run", say("%d sheets, %d changes, %d stopped %s; currents in %d corners of the wires add up to %.1g A", seeds, rounds, stopped, words.c_str(), corners, worst));
}

// A part that conducts, "X1", at 5 V or behind a resistor. Nothing ties the circuit to its ground: what is left of sums that are not exact
// cannot flow off there, and currents beyond all measure show at once.
struct Afloat {
    struct Way {
        Is                       is;
        std::vector<std::string> plus, minus;
        const char*              weak = nullptr;  // the value that lets it burn out at 5 V
        double                   value = 0.0;
    };
    Sheet s;
    Live  l;
    int   x = -1;

    Afloat(const Way& w, bool straight) {
        Draft      d("", "");
        const auto join = [&](const std::string& pin, const char* net) {
            Spot at;
            if (d.sheet.pinAt(pin, at)) d.label(net, at.x, at.y);
        };
        d.put(Is::Supply, "V1", 0, 0, 0, {{"volts", 5.0}, {"amps", 50.0}}), d.put(Is::Resistor, "R1", 40, 20, 0, {{"ohms", 100.0}});
        d.put(Is::Resistor, "R8", 40, 0), d.put(Is::Resistor, "R9", 40, 10), d.ground(60, 0);
        join("V1.+", "PLUS"), join("V1.-", "MINUS"), join("R1.1", "PLUS"), join("R1.2", "BEHIND");
        d.put(w.is, "X1", 20, 0);
        for (const std::string& pin : w.plus) join("X1." + pin, straight ? "PLUS" : "BEHIND");
        for (const std::string& pin : w.minus) join("X1." + pin, "MINUS");
        s = d.done(), x = placeOf(s, "X1");
        l.window(0.01);
    }
    Part&         part() { return s.parts[static_cast<size_t>(x)]; }
    const Device* device() { return l.device(placeOf(s, "X1")); }
    double        across() { return l.across(placeOf(s, "R1")); }
};
const std::vector<Afloat::Way>& waysAfloat() {
    static const std::vector<Afloat::Way> ways = {
        {Is::Diode, {"A"}, {"K"}},      {Is::Led, {"A"}, {"K"}},      {Is::Zener, {"K"}, {"A"}, "ohms", 5.0}, {Is::Zener, {"A"}, {"K"}, "ohms", 5.0}, {Is::Rgb, {"R"}, {"COM"}},
        {Is::Rgb, {"G"}, {"COM"}},      {Is::Rgb, {"B"}, {"COM"}},    {Is::Npn, {"B", "C"}, {"E"}},           {Is::Pnp, {"E"}, {"B", "C"}}, {Is::Nmos, {"G", "D"}, {"S"}},
        {Is::Nmos, {"S"}, {"G", "D"}, "rise", 1e3}, {Is::Pmos, {"S"}, {"G", "D"}}, {Is::Resistor, {"1"}, {"2"}, "ohms", 1.0}, {Is::Fuse, {"1"}, {"2"}}};
    return ways;
}

// With other values, or as another model, a part goes on with what flows through it; the same voltage might be far too much for it.
void testNewValues() {
    std::string bad;
    int         changes = 0;
    double      worst   = 0.0;
    for (const Afloat::Way& w : waysAfloat()) {
        const Kind& k = kindOf(w.is);
        struct Other { std::string name; Part part; };
        std::vector<Other> others;
        Afloat             start(w, false);
        const Part         first = start.part();
        for (size_t f = 0; f < k.fields.size(); ++f)
            for (double v : {k.fields[f].lo, k.fields[f].hi}) others.push_back({std::string(k.fields[f].key) + " " + say("%g", v), first}), others.back().part.v[f] = v;
        for (const Model& m : k.models) {
            others.push_back({m.name, first});
            for (const auto& v : m.values) others.back().part.put(v.first, v.second);
        }
        auto a = std::make_unique<Afloat>(w, false);
        a->l.update(a->s), a->l.run(1e-3, kPatience);
        for (const Other& o : others)
            for (const Part* p : {&o.part, &first}) {
                a->part() = *p, a->l.update(a->s), a->l.run(2e-4, kPatience), ++changes;
                Afloat fresh(w, false);
                fresh.part() = *p, fresh.l.update(fresh.s), fresh.l.run(1e-3, kPatience);
                const double gap = std::fabs(a->across() - fresh.across());
                const bool   dead = !a->l.error().empty() || !fresh.l.error().empty();
                if (dead || gap > 0.05) bad += std::string(" ") + k.name + ", " + o.name + (p == &first ? " and back" : "") + ": " + (dead ? a->l.error() + fresh.l.error() : say("%.3f V off", gap)) + ";";
                else worst = std::max(worst, gap);
                if (!dead && !a->device()->burnt) continue;
                a = std::make_unique<Afloat>(w, false);
                a->l.update(a->s), a->l.run(1e-3, kPatience);
            }
    }
    result(bad.empty(), "Other values and models, while it conducts", bad.empty() ? say("%d changes: %.1f mV at most from a circuit that began with them", changes, 1e3 * worst) : bad.substr(1, 1500));
}

// What burnt is a new part as soon as the circuit is changed: cold, and without the voltage that lay across its gap.
void testNewParts() {
    std::string bad;
    int         burnt = 0;
    for (const Afloat::Way& w : waysAfloat()) {
        const std::string name = kindOf(w.is).name;
        Afloat            a(w, true);
        if (w.weak) a.part().put(w.weak, w.value);
        a.l.update(a.s);
        for (int k = 0; k < 200 && a.l.error().empty() && !a.device()->burnt; ++k) a.l.run(0.01, kPatience);
        for (const char* other : {"R8", "R9"}) {  // at once, and when the burnt one is cold
            if (!a.device()->burnt) {
                bad += " " + name + ": does not burn" + (a.l.error().empty() ? ";" : ", " + a.l.error());
                break;
            }
            a.s.erase({partOf(a.s, other).id}), a.l.update(a.s);
            const bool fresh = !a.device()->burnt && a.device()->celsius() < 26.0;
            a.l.run(0.3, kPatience);
            if (!fresh || !a.l.error().empty()) bad += " " + name + (fresh ? ": " + a.l.error() : ": not a new one;");
            else ++burnt;
        }
    }
    result(bad.empty(), "What burnt is new in a changed circuit", bad.empty() ? say("%d times: cold, whole, and it goes on", burnt) : bad.substr(1, 1500));
}

// A change must not disturb what goes on: charges, currents, programs.
void testChanges() {
    Sheet s = exampleNamed("lowpass")->make();
    partOf(s, "V1").put("high", 5.0), partOf(s, "V1").put("low", 5.0), partOf(s, "C1").put("holds", 1e6);
    Live l;
    l.window(4e-3), l.update(s), l.run(2e-3, kPatience);
    const int    c     = placeOf(s, "C1");
    const double full  = l.across(c);
    s.erase({partOf(s, "R1").id});  // the capacitor keeps its charge
    l.update(s), l.run(2e-3, kPatience);
    const double kept = l.across(placeOf(s, "C1"));
    // A program goes on when something else is changed, and only a new text starts it anew.
    Sheet p = exampleNamed("pi")->make();
    Live  k;
    k.window(1.0), k.update(p), k.run(1.25, kPatience);
    const std::string before = k.computer(placeOf(p, "PI1"))->program().printed();
    partOf(p, "R1").put("ohms", 470.0), k.update(p), k.run(0.5, kPatience);
    const std::string after = k.computer(placeOf(p, "PI1"))->program().printed();
    partOf(p, "PI1").text = "print('new')\n", k.update(p);
    const int  id = partOf(p, "PI1").id;
    const bool waits = k.edited(id);
    k.program(id), k.run(0.1, kPatience);
    const std::string fresh = k.computer(placeOf(p, "PI1"))->program().printed();
    // Real wires: 1 A through 0.64 mm of copper drops 17.2e-9 l / A volts on its way.
    Draft d("", "");
    d.put(Is::CurrentSource, "I1", 0, 4, 0, {{"amps", 1.0}}), d.put(Is::Resistor, "R1", 40, 0, 0, {{"ohms", 1.0}, {"watts", 100.0}});
    d.wire("I1.out 0,0 R1.1"), d.wire("R1.2 42,8 0,8 I1.in"), d.ground(0, 8), d.set("wires", 1.0);
    Live w;
    w.window(1e-3), w.update(d.done()), w.run(1e-3, kPatience);
    int wire = 0;
    for (size_t i = 0; i < w.sheet().wires.size(); ++i)
        if (Sheet::length(w.sheet().wires[i]) == 40) wire = static_cast<int>(i);
    const double drop = std::fabs(w.wireVolts(wire, false) - w.wireVolts(wire, true)), want = metalOf(0).rho * 40 * 0.00254 / (kPi * 0.00032 * 0.00032);
    result(std::fabs(full - 5.0) < 1e-3 && std::fabs(kept - full) < 2e-3 && after.size() > before.size() && after.compare(0, before.size(), before) == 0 && waits && fresh.compare(0, 4, "new\n") == 0 && std::fabs(drop / want - 1.0) < 0.05,
           "A change does not disturb the rest", say("the capacitor had %.4f V and has %.4f V; the program went on; 10 cm of wire at 1 A: %.3f mV (%.3f)", full, kept, 1e3 * drop, 1e3 * want));
}

// The analyses against closed forms.
void testAnalyses() {
    auto at = [](const Chart& c, size_t curve, double x, bool second = false) {
        const std::vector<double>& y = second ? c.curves[curve].y2 : c.curves[curve].y;
        for (size_t i = 0; i + 1 < c.x.size(); ++i)
            if (c.x[i] <= x && c.x[i + 1] >= x) return y[i] + (y[i + 1] - y[i]) * (c.log ? std::log(x / c.x[i]) / std::log(c.x[i + 1] / c.x[i]) : (x - c.x[i]) / (c.x[i + 1] - c.x[i]));
        return std::nan("");
    };
    const Sheet  rc = exampleNamed("lowpass")->make();
    const double f0 = 1.0 / (2.0 * kPi * 1001.0 * 1e-7);
    const Chart  a  = bode(rc, 0, 10.0, 1e6, 201);
    const double db = a.error.empty() ? at(a, 1, f0) : 0.0, deg = a.error.empty() ? at(a, 1, f0, true) : 0.0, ten = a.error.empty() ? at(a, 1, 10.0 * f0) : 0.0;
    const Chart  r  = bode(exampleNamed("resonance")->make(), 0, 1000.0, 2e4, 2001);
    double       peak = -1e9, where = 0.0;
    for (size_t i = 0; r.error.empty() && i < r.x.size(); ++i)
        if (r.curves[1].y[i] > peak) peak = r.curves[1].y[i], where = r.x[i];
    const Chart  o    = bode(exampleNamed("opamp")->make(), 0, 100.0, 1e7, 401);
    double       edge = 0.0;
    for (size_t i = 0; o.error.empty() && i < o.x.size(); ++i)
        if (edge == 0.0 && o.curves[1].y[i] < o.curves[1].y[0] - 3.01) edge = o.x[i];
    Sheet        os  = exampleNamed("opamp")->make();
    const double gbw = partOf(os, "U1").get("gbw");
    result(a.error.empty() && r.error.empty() && o.error.empty() && std::fabs(db + 3.0103) < 0.02 && std::fabs(deg + 45.0) < 0.2 && std::fabs(ten + 20.04) < 0.05 && std::fabs(where / 5032.9 - 1.0) < 2e-3 && std::fabs(peak - 26.4) < 0.2 && std::fabs(edge / (gbw / 11.0) - 1.0) < 0.08,
           "Frequency response", say("RC at %.0f Hz: %.3f dB, %.2f\xC2\xB0, a decade on %.2f dB; resonance %.1f Hz, %.2f dB; amplifier up to %.1f kHz (%.1f) %s%s%s", f0, db, deg, ten, where, peak, 1e-3 * edge, 1e-3 * gbw / 11.0, a.error.c_str(), r.error.c_str(), o.error.c_str()));

    // A diode's characteristic, and what the temperature does to it.
    Draft d("", "");
    d.put(Is::Supply, "V1", 0, 4, 0, {{"volts", 0.6}, {"amps", 10.0}, {"ohms", 1e-6}}), d.put(Is::Diode, "D1", 6, 0, 0, {}, "1N4148").trace = kTraceAmps;
    d.wire("V1.+ 0,0 D1.A"), d.wire("D1.K 10,0 10,8 0,8 V1.-"), d.ground(0, 8);
    Sheet        ds = d.done();
    const Chart  c  = sweep(ds, partOf(ds, "V1").id, partOf(ds, "V1").kind().field("volts"), 0.3, 0.7, false, 41);
    const Part   q  = partOf(ds, "D1");
    double       off = 0.0;
    for (size_t i = 0; c.error.empty() && i < c.x.size(); ++i) {
        double amps = 0.0;  // Shockley's equation with the series resistance
        for (int n = 0; n < 200; ++n) {
            const double vt = 0.0258520 * 298.15 / 300.0 * q.get("n"), e = std::exp((c.x[i] - amps * q.get("rs")) / vt), f = amps - q.get("is") * (e - 1.0);
            amps -= f / (1.0 + q.get("is") * e * q.get("rs") / vt);
        }
        off = std::max(off, std::fabs(c.curves[0].y[i] / amps - 1.0));
    }
    Draft h("", "");
    h.put(Is::CurrentSource, "I1", 0, 4, 0, {{"amps", 1e-3}}), h.put(Is::Diode, "D1", 6, 4, 1, {}, "1N4148").trace = kTraceVolts;
    h.wire("I1.out 0,0 6,0 D1.A"), h.wire("D1.K 6,8 0,8 I1.in"), h.ground(0, 8);
    const Chart  w     = sweep(h.done(), 0, 0, 0.0, 100.0, false, 11);
    const double slope = w.error.empty() ? (w.curves[0].y.back() - w.curves[0].y.front()) / 100.0 : 0.0;
    result(c.error.empty() && w.error.empty() && off < 1e-3 && slope < -1.7e-3 && slope > -2.4e-3, "Sweeps: a diode's characteristic and its temperature", say("within %.1g of Shockley's equation; %.2f mV/K", off, 1e3 * slope));

    // Noise: 4 k T R, and together k T / C.
    double             total = 0.0;
    std::vector<Share> shares;
    Sheet              quiet = rc;
    partOf(quiet, "V1").trace = 0, partOf(quiet, "C1").put("esr", 0.0);
    quiet.erase({partOf(quiet, "in").id});
    const Chart  z = noise(quiet, 0, 1.0, 1e8, 401, total, shares);
    const double density = z.error.empty() ? z.curves[0].y[0] : 0.0, kt = 1.380649e-23 * 298.15;
    result(z.error.empty() && std::fabs(density / std::sqrt(4.0 * kt * 1001.0) - 1.0) < 5e-3 && std::fabs(total / std::sqrt(kt / 1e-7) - 1.0) < 1e-2 && !shares.empty() && shares[0].part2 > 0.99, "Noise of a circuit",
           say("%.3f nV/\xE2\x88\x9AHz (%.3f), together %.4f \xC2\xB5V (%.4f), %.1f %% of it from the resistor %s", 1e9 * density, 1e9 * std::sqrt(4.0 * kt * 1001.0), 1e6 * total, 1e6 * std::sqrt(kt / 1e-7), shares.empty() ? 0.0 : 100.0 * shares[0].part2, z.error.c_str()));

    // The overtones of a square wave: 4 A / (n pi) for odd n; and what feedback does to an amplifier's distortion.
    Live l;
    l.window(0.02), l.update(rc), l.run(0.0301, kPatience);
    const Chart f = spectrum(l.record, l.channels(), l.time() - 0.02, l.time());
    double      worst = 0.0;
    for (int n : {1, 3, 5, 7}) {
        double high = 0.0;
        for (size_t i = 0; f.error.empty() && i < f.x.size(); ++i)
            if (std::fabs(f.x[i] - 1000.0 * n) < 150.0) high = std::max(high, f.curves[0].y[i]);
        worst = std::max(worst, std::fabs(high / (4.0 * 2.5 / (n * kPi)) - 1.0));
    }
    double hertz = 0.0, size = 0.0, bent[2] = {};
    for (int side = 0; side < 2; ++side) {
        Sheet p = exampleNamed("pushpull")->make();
        partOf(p, "S1").put("on", side == 0 ? 1.0 : 0.0);
        Live k;
        k.window(0.01), k.update(p), k.run(0.0151, kPatience);
        strongest(spectrum(k.record, k.channels(), k.time() - 0.01, k.time()), 1, hertz, size, bent[side]);
    }
    result(worst < 0.02 && std::fabs(hertz - 1000.0) < 5.0 && bent[0] > 0.03 && bent[1] < 0.004, "Spectrum", say("overtones of a square wave within %.1f %%; the power amplifier bends a sine by %.1f %%, with feedback around it by %.2f %%", 100.0 * worst, 100.0 * bent[0], 100.0 * bent[1]));
}

// The scope's window only says how much time is shown. What the circuit does must not depend on it.
void testWindows() {
    std::string words;
    bool        good = true;
    for (double window : {0.02, 5.0, 500.0}) {
        Sheet s = exampleNamed("thermometer")->make();
        partOf(s, "RT1").put("celsius", 40.0);
        Live l;
        l.window(window), l.update(s), l.run(0.9, kPatience);
        const std::string text = l.computer(placeOf(s, "PI1"))->program().printed();
        good = good && text == "40.0 degrees\n40.0 degrees\n" && l.device(placeOf(s, "D1"))->seen(kGlow) > 0.05;
        if (text != "40.0 degrees\n40.0 degrees\n") words += say(" SPI at %g s: ", window) + text;
    }
    for (double window : {0.02, 2.0, 200.0}) {
        Sheet s = exampleNamed("distance")->make();
        Live  l;
        l.window(window), l.update(s), l.run(0.05, kPatience);
        const std::string text = l.computer(placeOf(s, "ESP1"))->program().printed();
        good = good && text.compare(0, 7, "49.9 cm") == 0;
        if (text.compare(0, 7, "49.9 cm") != 0) words += say(" echo at %g s: ", window) + text;
    }
    double worst = 0.0;
    for (double window : {1e-5, 1e-2, 10.0}) {
        Sheet s = exampleNamed("counter")->make();
        partOf(s, "V1").put("hertz", 1e6);
        Live l;
        l.window(window), l.update(s), l.run(6e-5, kPatience);
        worst = std::max(worst, std::fabs(l.record.figures(traceOf(l, "V(Q3)"), 1e-5, l.time()).hertz / 125e3 - 1.0));
    }
    double spread[2] = {1e9, -1e9};
    for (double window : {4e-3, 0.4, 40.0}) {
        Sheet s = exampleNamed("pushpull")->make();
        Live  l;
        l.window(window), l.update(s), l.run(6e-3, kPatience);
        const double rms = l.record.figures(traceOf(l, "V(out)"), 2e-3, 6e-3).rms;
        spread[0] = std::min(spread[0], rms), spread[1] = std::max(spread[1], rms);
    }
    result(good && worst < 1e-3 && spread[1] / spread[0] < 1.01, "The scope's window changes nothing in the circuit",
           say("a computer reads a chip and an echo alike from 0.02 s to 500 s; 1 MHz divided by 8 within %.1g; an amplifier's RMS within %.2f %%%s", worst, 100.0 * (spread[1] / spread[0] - 1.0), words.c_str()));
}

// Energy comes from the sources alone; every other part turns what it takes into heat, light and work, or holds it in its
// fields for a while.
void testEnergy() {
    int         parts = 0, circuits = 0;
    double      worst = 0.0, sums = 0.0;
    std::string where, bad;
    for (const Example& e : examples()) {
        Sheet s = opened(e);
        if (std::string(e.key) == "relay") partOf(s, "S1").pressed = true;  // (else nothing flows)
        Live         l;
        const double w = s.option("window", 0.02);
        l.window(w), l.update(s), l.run(w, kPatience);
        Engine&             g = *l.engine();
        const size_t        n = static_cast<size_t>(g.count());
        std::vector<double> in(n), out(n), i0(n), o0(n), held(n);
        for (size_t k = 0; k < n; ++k) held[k] = g.device(static_cast<int>(k)).stored(g.local(static_cast<int>(k)).data()), i0[k] = g.watts(static_cast<int>(k)), o0[k] = g.device(static_cast<int>(k)).heat();
        double       all = 0.0;
        const double until = g.time() + w;
        while (g.time() < until && g.step(until))
            for (size_t k = 0; k < n; ++k) {
                const double h = g.lastStep(), i = g.watts(static_cast<int>(k)), o = g.device(static_cast<int>(k)).heat();
                in[k] += 0.5 * h * (i + i0[k]), out[k] += 0.5 * h * (o + o0[k]), i0[k] = i, o0[k] = o;
                all += 0.5 * h * std::fabs(i);
            }
        ++circuits;
        for (size_t i = 0; i < l.sheet().parts.size(); ++i) {
            const int k = l.deviceOf(static_cast<int>(i));
            if (k < 0 || givesEnergy(l.sheet().parts[i].is)) continue;
            const double off = std::fabs(in[static_cast<size_t>(k)] - out[static_cast<size_t>(k)] - g.device(k).stored(g.local(k).data()) + held[static_cast<size_t>(k)]) / all;
            ++parts;
            if (off > worst) worst = off, where = std::string(e.key) + " " + l.sheet().parts[i].name;
        }
        for (int k = 0; k < 9; ++k) l.run(w / 3.0, kPatience);
        const Live::Balance b = l.balance();
        sums = std::max(sums, std::fabs(b.given - b.used - b.kept) / b.given);
        const std::string key = e.key;
        const double      want = key == "resonance" ? 0.5 / 15.2 : key == "led" ? 9.0 * 0.0183 : key == "opamp" ? 18.0 * (350e-6 + 3.3 * (1.0 / 10e3 + 1.0 / 11e3) / kPi) : 0.0;
        if (want > 0.0 && off(b.given, want) > 0.02) bad += say(" %s: the sources give %.4g W instead of %.4g;", e.key, b.given, want);
    }
    result(worst < 5e-3 && sums < 2e-3 && bad.empty(), "Energy comes from the sources and is not lost",
           say("%d parts of %d circuits: what each took is its heat or in its fields within %.2g %% (%s); the panel adds up within %.1g %%%s", parts, circuits, 100.0 * worst, where.c_str(), 100.0 * sums, bad.c_str()));
}

// A coil's current cannot stop at once: when a switch cuts it off, the voltage rises until a spark jumps off the wire. A diode
// across the coil gives the current its way, and nothing happens.
void testSpark() {
    double most[2] = {}, amps[2] = {}, off[2] = {}, field = 0.0;
    int    told[2] = {};
    for (int diode = 0; diode < 2; ++diode) {
        Draft d("", "");
        d.put(Is::Battery, "BT1", 0, 0, 0, {{"volts", 12.0}, {"ohms", 0.1}}), d.put(Is::Switch, "S1", 3, -4, 0, {{"on", 1.0}});
        d.put(Is::Inductor, "L1", 8, 0, 1, {{"henries", 0.1}, {"ohms", 12.0}, {"farads", 1e-10}, {"core", 2e5}});
        if (diode) d.put(Is::Diode, "D1", 12, 0, 3), d.wire("D1.K 12,-4 8,-4"), d.wire("D1.A 12,4 8,4");
        d.wire("BT1.+ 0,-4 S1.1"), d.wire("S1.2 8,-4 L1.1"), d.wire("BT1.- 0,4 8,4 L1.2"), d.ground(0, 4);
        Sheet s = d.done();
        Live  l;
        partOf(s, "L1").trace = kTraceVolts;
        l.window(0.05), l.update(s);
        l.run(0.1, kPatience);
        const int coil = placeOf(s, "L1");
        amps[diode]    = l.through(coil);
        if (!diode) field = 0.5 * 0.1 * amps[0] * amps[0];
        partOf(s, "S1").put("on", 0.0), l.update(s);
        l.run(0.045, kPatience);
        const Record::Figures f = l.record.figures(traceOf(l, "V(L1)"), l.time() - 0.05, l.time(), false);
        most[diode] = std::max(std::fabs(f.low), std::fabs(f.high));
        for (const Event& e : l.events()) told[diode] += e.kind == Event::Spark;
        off[diode] = l.through(coil);
    }
    result(told[0] == 1 && told[1] == 0 && most[0] > 7900.0 && most[0] < 8250.0 && most[1] < 14.0 && std::fabs(off[0]) < 1e-3,
           "A coil that is cut off: a spark, or a diode", say("%.2f A (%.0f mJ): %.0f V and %d message; with a diode %.1f V and %d", amps[0], 1e3 * field, most[0], told[0], most[1], told[1]));

    // Only an ideal amplifier can go on for ever: it gets back three times the voltage that it gives, and no spark stops it.
    Rig r;
    r.part(Is::VoltageGain, {{"gain", 3.0}}, {1, 0, 2, 0});
    r.coil(1e-3, 2, 1);
    r.resistor(10.0, 1, 0);
    r.part(Is::CurrentSource, {{"amps", 1e-3}}, {1, 0});
    r.build(1e-4);
    const bool ran = r.run(1.0);
    result(!ran && r.e.endless() && r.e.error().find("without end") != std::string::npos, "What feeds itself for ever is told in words", say("after %.2f ms: %s", 1e3 * r.e.time(), r.e.error().c_str()));
}

// What the scope says of a wave: how often it repeats, and where its picture has to begin to stand still.
void testReadings() {
    // Draws one trace into a record, in steps that are not all alike.
    auto draw = [](Record& r, double (*wave)(double), double until, double step, double window) {
        std::mt19937 rng(5);
        double       v[Record::kMost] = {};
        for (double t = 0.0; t < until; t += step * (0.5 + static_cast<double>(rng() % 1000) / 1000.0)) v[0] = wave(t), r.add(t, v, window / 4096.0);
    };
    struct Case {
        const char* what;
        double (*wave)(double);
        double window, step, want, until = 0.0;
    };
    const Case cases[] = {
        {"two periods of a sine", [](double t) { return std::sin(6283.185307 * t + 1.0); }, 2e-3, 5e-6, 1000.0},
        {"pulses, each with an echo", [](double t) { const double u = std::fmod(t, 1e-6); return u < 4e-8 ? 5.0 : u > 2e-7 && u < 2.4e-7 ? 4.0 : 0.0; }, 2e-6, 2e-9, 1e6},
        {"a wave too quick to be drawn", [](double t) { return std::sin(6.283185307e6 * t); }, 2e-2, 5e-8, 1e6},
        {"quick pulses with echoes", [](double t) { const double u = std::fmod(t, 1e-6); return u < 1e-7 ? 5.0 : u > 3e-7 && u < 4e-7 ? 4.0 : 0.0; }, 2e-2, 8e-9, 1e6},
        {"a wave that has just become quicker", [](double t) { return t < 0.02 ? std::sin(628.3185307 * t) : std::sin(1256.637061 * t); }, 2e-2, 4e-5, 200.0},
        {"a ripple of 2 mV on 2.6 V", [](double t) { return 2.6 + 1e-3 * std::sin(3000.0 * t); }, 2e-2, 2e-5, 0.0},
        {"no wave: it never repeats", [](double t) { return std::sin(1000.0 * t) + std::sin(1618.0339 * t) + std::sin(2718.28 * t); }, 2e-2, 2e-5, 0.0},
        {"pulses after a pause, one cut short", [](double t) { return t < 0.5 || (t > 1.35 && t < 1.95 && std::fmod(t, 0.01) < (t < 1.6 ? 0.003 : 0.007) && std::fabs(t - 1.5514) > 1e-4) ? 3.3 : 0.0; }, 4.0, 3e-5, 100.0, 2.5},
        {"... long after them", [](double t) { return t > 1.35 && t < 1.95 && std::fmod(t, 0.01) < 0.003 ? 3.3 : 0.0; }, 4.0, 3e-4, 0.0, 7.0},
        {"two bursts of quick pulses", [](double t) { return (t < 0.5 || (t > 1.35 && t < 1.95)) && std::fmod(t, 1e-3) < 3e-4 ? 3.3 : 0.0; }, 4.0, 1e-5, 1e3, 2.5},
    };
    std::string bad;
    double      worst = 0.0;
    for (const Case& c : cases) {
        const double until = c.until > 0.0 ? c.until : 4.0 * c.window > 0.05 && c.step < 1e-6 ? 0.6 * c.window : 3.4 * c.window;
        Record       r;
        draw(r, c.wave, until, c.step, c.window);
        const double hz = r.figures(0, std::max(0.0, r.to() - 3.0 * c.window), r.to()).hertz;
        if (c.want > 0.0) worst = std::max(worst, off(hz, c.want));
        if (c.want > 0.0 ? off(hz, c.want) > 3e-3 : hz != 0.0) bad += say(" %s: %.6g Hz instead of %.6g;", c.what, hz, c.want);
    }
    // The picture begins at the same point of the wave, whenever one looks.
    Record r;
    draw(r, cases[1].wave, 7e-6, 2e-9, 2e-6);
    double jitter = 0.0;
    int    looks  = 0;
    for (double t = 4.5e-6; t < r.to(); t += 3.7e-8) {
        const double at = r.still(0, t, 2e-6), u = at / 1e-6;
        if (at < 0.0 || at > t - 2e-6) bad += say(" no beginning found at %.3g s;", t);
        jitter = std::max(jitter, std::fabs(u - std::round(u))), ++looks;
    }
    result(bad.empty() && jitter < 0.004, "Readings of the scope", say("%d waves, frequencies within %.1g; a picture stands still within %.2g %% of a period in %d looks%s", static_cast<int>(sizeof cases / sizeof cases[0]), worst, 100.0 * jitter, looks, bad.c_str()));
}

// Groups that are moved: what was connected stays connected, and nothing new is, but for what is put on top of something else.
// A few hopeless cases are allowed, above all where something was put on top of something else: pins side by side, with no
// room left for a wire between them.
void testMoves() {
    std::mt19937 rng(5);
    int          moves = 0, met = 0, failed = 0, tight = 0;
    std::string  where;
    for (const Example& e : examples())
        for (int r = 0; r < 48; ++r) {
            Sheet s = e.make();
            s.tidy();
            std::set<int>  ids;
            const unsigned one = r % 3 == 0 ? 6 : r % 3 == 1 ? 3 : 2;
            for (const Part& p : s.parts)
                if (rng() % one == 0) ids.insert(p.id);
            for (const Wire& w : s.wires)
                if (r % 2 && rng() % one == 0) ids.insert(w.id);
            const int far = r % 4 ? 8 : 40, dx = static_cast<int>(rng() % static_cast<unsigned>(2 * far + 1)) - far, dy = static_cast<int>(rng() % static_cast<unsigned>(2 * far + 1)) - far;
            if (ids.empty() || (!dx && !dy)) continue;
            bool contact = false;
            ++moves;
            if (!SheetChecks::move(s, ids, dx, dy, contact)) ++(contact ? tight : failed), where += say(" %s", e.key);
            met += contact;
        }
    result(failed <= moves / 600 && tight <= met / 25, "Moving keeps the connections", say("%d groups moved; %d were put on something else, and only that is connected with them, but for %d; of the others, no way was found in %d%s", moves, met, tight, failed, where.c_str()));
}

// A meter settles quickly, and its number stands still while the voltage swings: over and over it is read, half a second of the
// user's time after the start and later.
void testMeters() {
    struct Case {
        const char* what;
        Values      source;                          // of a generator; or none: the divider, whose switch is closed on the way
        double      speed;                           // simulated seconds a second of the user's
        double      from, until;                     // when it is read (s of the user's time)
        double      mean, rms, meanOff, rmsOff;      // what it should show, and how far from that it may be
    };
    const double root = std::sqrt(2.0);
    const Case   cases[] = {
        {"a steady voltage after a switch", {}, 1.0, 0.55, 2.0, 9.0 * 0.5 * 1000.0 / 3500.0, 9.0 * 0.5 * 1000.0 / 3500.0, 2e-3, 2e-3},
        {"mains, twenty times slowed down", {{"shape", 3.0}, {"low", -325.0}, {"high", 325.0}, {"hertz", 50.0}}, 0.05, 1.7, 5.0, 0.0, 325.0 / root, 0.05, 0.05},
        {"mains in real time", {{"shape", 3.0}, {"low", -325.0}, {"high", 325.0}, {"hertz", 50.0}}, 1.0, 0.6, 1.5, 0.0, 325.0 / root, 0.05, 0.05},
        {"30 % of 5 V, 490 times a second", {{"shape", 0.0}, {"low", 0.0}, {"high", 5.0}, {"hertz", 490.0}, {"duty", 30.0}, {"rise", 1e-6}}, 0.02, 0.8, 3.0, 1.5, 5.0 * std::sqrt(0.3), 4e-3, 4e-3},
        {"a triangle on a voltage", {{"shape", 1.0}, {"low", 2.0}, {"high", 3.0}, {"hertz", 1e4}}, 2.7e-4, 1.6, 4.0, 2.5, std::sqrt(6.25 + 1.0 / 12.0), 1e-3, 1e-3},
    };
    std::string bad;
    double      worst = 0.0;
    int         reads = 0;
    for (const Case& c : cases) {
        Sheet s;
        if (c.source.empty()) {
            s = exampleNamed("divider")->make();
        } else {
            Draft d("", "");
            d.put(Is::Generator, "V1", 0, 0, 0, {}), d.put(Is::Resistor, "R1", 6, 0, 1, {{"ohms", 1e6}, {"watts", 1.0}});
            d.wire("V1.+ 0,-4 6,-4 R1.1"), d.wire("V1.- 0,4 6,4 R1.2"), d.ground(0, 4);
            s = d.done();
            for (const auto& [key, value] : c.source) partOf(s, "V1").put(key, value);
        }
        const char* part = c.source.empty() ? "VM1" : "R1";
        Live        l;
        l.window(1.0 * c.speed), l.gate(0.5 * c.speed), l.update(s);
        if (c.source.empty()) l.run(1.3, kPatience), partOf(s, "S1").put("on", 1.0), l.update(s);
        const int    p     = placeOf(s, part);
        const double begun = l.time();
        while (l.time() - begun < c.until * c.speed) {
            l.run(0.053 * c.speed, kPatience);
            if (l.time() - begun < c.from * c.speed) continue;
            const Live::Means m = l.meter(p);
            const double      a = std::fabs(m.volts - c.mean), b = std::fabs(m.rmsVolts - c.rms);
            worst = std::max(worst, std::max(a, b) / c.rms), ++reads;
            if (m.acVolts != (c.mean == 0.0)) bad += say(" %s, %.2f s: %s;", c.what, (l.time() - begun) / c.speed, m.acVolts ? "AC" : "not AC");
            if (a > c.meanOff || b > c.rmsOff) bad += say(" %s, %.2f s: %.5g and %.5g V instead of %.5g and %.5g;", c.what, (l.time() - begun) / c.speed, m.volts, m.rmsVolts, c.mean, c.rms);
            if (bad.size() > 400) break;
        }
    }
    // What is slow is followed, as by a real meter: a sine that takes two seconds, never more than a quarter of a second late.
    double late = 0.0;
    {
        Draft d("", "");
        d.put(Is::Generator, "V1", 0, 0, 0, {{"shape", 3.0}, {"low", -1.0}, {"high", 1.0}, {"hertz", 0.5}}), d.put(Is::Resistor, "R1", 6, 0, 1, {{"ohms", 1e6}});
        d.wire("V1.+ 0,-4 6,-4 R1.1"), d.wire("V1.- 0,4 6,4 R1.2"), d.ground(0, 4);
        const Sheet s = d.done();
        Live        l;
        l.window(4.0), l.gate(0.5), l.update(s);
        const int p = placeOf(s, "R1");
        for (int k = 0; k < 150; ++k) {
            l.run(0.05, kPatience);
            if (l.time() > 0.6) late = std::max(late, std::fabs(l.meter(p).volts - std::sin(kPi * (l.time() - 0.25))));
        }
    }
    if (late > 0.05) bad += say(" a slow sine: %.3f V from where it was a quarter of a second ago;", late);
    // What is switched off goes to zero: at no moment does it look like an alternating voltage.
    {
        Draft d("", "");
        d.put(Is::Battery, "BT1", 0, 0, 0, {{"volts", 9.0}}), d.put(Is::Switch, "S1", 3, -4, 0, {{"on", 1.0}}), d.put(Is::Resistor, "R1", 6, 0, 1, {{"ohms", 1e3}});
        d.wire("BT1.+ 0,-4 S1.1"), d.wire("S1.2 6,-4 R1.1"), d.wire("BT1.\xE2\x88\x92 0,4 6,4 R1.2"), d.ground(0, 4);
        Sheet s = d.done();
        Live  l;
        l.window(5.0), l.gate(0.5), l.update(s);
        l.run(1.0, kPatience);
        const int    p  = placeOf(s, "R1");
        const double on = l.meter(p).volts;
        partOf(s, "S1").put("on", 0.0), l.update(s);
        int swings = 0;
        for (int k = 0; k < 60; ++k) l.run(1.0 / 60.0, kPatience), swings += l.meter(p).acVolts;
        const double off = l.meter(p).volts;
        if (swings || std::fabs(on - 9.0) > 0.05 || std::fabs(off) > 1e-3) bad += say(" switched off: %.3f V, then %.3g V, %d times called AC;", on, off, swings);
    }
    result(bad.empty(), "Meters settle and stand still", say("%d signals, %d readings within %.2g %% of the true mean and RMS; a slow one is followed%s", static_cast<int>(sizeof cases / sizeof cases[0]), reads, 100.0 * worst, bad.c_str()));
}

// One of the ready circuits, at work.
struct Runner {
    bool   complete = true;  // (stands before the sheet: opening that finds it out)
    Sheet  s;
    Live   l;
    double window = 0.0;
    explicit Runner(const char* key) : s(opened(*exampleNamed(key), &complete)), window(s.option("window", 0.02)) { l.window(window), l.update(s); }
    void            go(double seconds) { l.run(seconds, kPatience); }
    void            put(const char* part, const char* key, double v) { partOf(s, part).put(key, v), l.update(s); }
    void            press(const char* part, bool down) { partOf(s, part).pressed = down, l.update(s); }
    Record::Figures of(const char* trace, double last = 0.0) { return figuresOf(l, trace, last > 0.0 ? last : window); }
    int             at(const char* part) { return placeOf(s, part); }
    double          seen(const char* part, Seen what) { return l.device(at(part))->seen(what); }
    std::string     printed(const char* part) { return l.computer(at(part))->program().printed(); }
};

// Every example: it is drawn without trouble, runs, has no mistakes that the review would find, and does what its text says.
void testExamples() {
    std::string bad, told;
    int         done = 0;
    auto        check = [&](const char* key, const char* what, double got, double want, double within) {
        ++done;
        if (!(std::fabs(got - want) <= within)) bad += say(" %s: %s %.5g instead of %.5g;", key, what, got, want);
    };
    // All of them: drawn well, and without a mistake.
    int sober = 0;
    for (const Example& e : examples()) {
        Runner r(e.key);
        if (r.s.option("trouble", 0.0) > 0.0) bad += std::string(" ") + e.key + ": " + r.s.about.substr(r.s.about.rfind('\n') + 1);
        if (std::any_of(r.s.parts.begin(), r.s.parts.end(), [](const Part& p) { return runsOutside(p); }) || !r.complete) {  // (it needs a real Python: app_tests.cpp; or a file that is not here)
            ++sober;
            continue;
        }
        r.go(1.5 * r.window);
        if (!r.l.error().empty()) bad += std::string(" ") + e.key + ": " + r.l.error();
        bool fine = r.l.events().empty();
        for (const Finding& f : review(r.l))
            if (f.level != Finding::Note) fine = false, bad += std::string(" ") + e.key + ": " + f.text;
        sober += fine;
    }
    {
        Runner r("led");
        r.go(1.0);
        const double u = r.of("V(D1)").mean, i = r.of("I(D1)").mean;
        check("led", "mA", 1e3 * i, 1e3 * (9.0 - u) / (390.0 + 1.7 + 0.01), 0.1);
        r.put("S1", "on", 0.0), r.go(1.0);
        check("led", "switched off, mA", 1e3 * r.l.through(r.at("D1")), 0.0, 1e-3);
        r.put("S1", "on", 1.0), r.put("R1", "ohms", 10.0), r.go(20.0);
        check("led", "dies at 10 ohms", r.l.device(r.at("D1"))->burnt ? 1.0 : 0.0, 1.0, 0.0);
    }
    {
        Runner r("divider");
        r.go(1.0), check("divider", "V", r.l.across(r.at("VM1")), 4.5, 0.01);
        r.put("S1", "on", 1.0), r.go(1.0), check("divider", "V with a load", r.l.across(r.at("VM1")), 9.0 * 0.5 * 1000.0 / 3500.0, 0.01);
    }
    {
        Runner r("lowpass");
        r.go(0.01), check("lowpass", "V at the top", r.of("V(out)").high, 5.0 / (1.0 + std::exp(-0.5e-3 / 1.001e-4)), 2e-3), check("lowpass", "Hz", r.of("V(out)").hertz, 1000.0, 1.0);
    }
    {
        Runner r("relay");
        r.press("S1", true), r.go(1.0);
        check("relay", "the lamp's watts", r.l.watts(r.at("LA1")), 5.0 * std::pow(12.6 / 12.0, 1.54), 0.1);
        r.l.forget(), r.press("S1", false), r.go(0.1);
        check("relay", "volts at the transistor as it opens", r.l.limits(r.at("Q1"))[1].most, 5.8, 0.4), check("relay", "the lamp is out", r.l.through(r.at("LA1")), 0.0, 1e-3);
        r.press("S1", true), r.go(0.2), r.s.erase({partOf(r.s, "D1").id}), r.l.update(r.s), r.l.forget(), r.press("S1", false), r.go(0.02);
        const double most = r.l.limits(r.at("Q1"))[1].most;
        if (!(most > 35.0)) bad += say(" relay: only %.3g V without the diode;", most);
        told = say("without its diode the relay's coil makes %.0f V", most);
    }
    {
        Runner r("resonance");
        const double x = 2.0 * kPi * 5033.0 * 0.01;
        r.go(0.03), check("resonance", "V", r.of("V(out)").rms * std::sqrt(2.0), x / 15.05, 0.3);
    }
    {
        // Two tuned circuits: V = I1 R1 + w M I2, 0 = I2 R2 + w M I1.
        Runner       r("wireless");
        const Part & t = r.s.parts[static_cast<size_t>(r.at("TR1"))], & v = r.s.parts[static_cast<size_t>(r.at("V1"))];
        const double m = coilsMutual(t.get("turns1"), 0.5 * t.get("diameter1"), t.get("turns1") * t.get("wire"), t.get("turns2"), 0.5 * t.get("diameter2"), t.get("turns2") * t.get("wire"), t.get("distance")), w = 2.0 * kPi * v.get("hertz") * m;
        r.go(3e-4);
        // (0.2 ohms: the coil's own resistance, small beside what the load gives back)
        check("wireless", "V at the load", r.of("V(R1)").rms * std::sqrt(2.0), 10.0 * w * 10.0 / (w * w + 0.2 * 10.0), 1.2);
    }
    {
        Runner r("echoes");
        r.go(0.98e-6);
        const int a = traceOf(r.l, "V(start)"), b = traceOf(r.l, "V(end)");
        // (forwards: 101 ns; at the start again after another 101)
        double there = 0.0, back = 0.0, v = 0.0;
        for (double t = 1e-9; t < 0.9e-6; t += 1e-10) {
            if (there == 0.0 && r.l.record.at(b, t, v) && v > 5.0) there = t;
            if (back == 0.0 && t > 6e-8 && r.l.record.at(a, t, v) && v > 2.5) back = t;
        }
        const double way = 20.0 / (0.66 * 299792458.0);
        check("echoes", "ns to the end", 1e9 * there, 1e9 * way + 1.0, 1.0), check("echoes", "ns until it is back", 1e9 * back, 2e9 * way + 1.0, 1.0);
    }
    {
        Runner r("mains");
        r.go(0.25), check("mains", "V", r.of("V(out)").mean, 5.0, 0.05), check("mains", "Hz of the ripple", r.of("V(raw)").hertz, 100.0, 0.5);
    }
    {
        Runner r("buck");
        r.go(1.5e-3);
        const double u = r.of("V(out)").mean, out = u * u / 5.0, in = -r.l.means(r.at("V1")).watts;
        check("buck", "V", u, 12.0 * 0.45 - 0.55 * 0.35, 0.35), check("buck", "efficiency", out / in, 0.9, 0.05);
    }
    {
        Runner r("garden");
        r.go(8.0), check("garden", "A by day", r.l.through(r.at("D2")), 0.0, 1e-6);
        r.put("PV1", "light", 0.0), r.go(0.5);
        if (!(r.l.through(r.at("D2")) > 5e-3)) bad += say(" garden: only %.3g A by night;", r.l.through(r.at("D2")));
    }
    {
        Runner r("amplifier");
        r.go(0.02);
        const auto f = r.of("V(out)");
        check("amplifier", "gain", (f.high - f.low) / 0.1, 36.0, 2.5);
    }
    {
        Runner r("opamp");
        r.go(0.01), check("opamp", "gain", r.of("V(out)").rms / r.of("V(in)").rms, 11.0, 0.05);
    }
    {
        Runner r("tracer");
        r.go(1.0), check("tracer", "mA", 1e3 * r.l.through(r.at("AM1")), 0.02 * 160.0, 0.2);
    }
    {
        Runner r("multivibrator");
        r.go(8.0), check("multivibrator", "Hz", r.of("V(left)", 6.0).hertz, 1.98, 0.06);
    }
    {
        Runner r("timer");
        r.go(10.0), check("timer", "s", 1.0 / r.of("V(out)", 8.0).hertz, 0.6931 * (10e3 + 2 * 68e3) * 1e-5, 0.03);
    }
    {
        Runner r("wien");
        r.go(0.1), check("wien", "Hz", r.of("V(out)").hertz, 1591.5, 25.0), check("wien", "V", r.of("V(out)").high, 3.2, 0.4);
    }
    {
        Runner r("counter");
        r.go(24.0), check("counter", "Hz", r.of("V(Q1)", 20.0).hertz, 1.0, 1e-3), check("counter", "Hz", r.of("V(Q2)", 20.0).hertz, 0.5, 1e-3), check("counter", "Hz", r.of("V(Q3)", 20.0).hertz, 0.25, 1e-3);
    }
    {
        // 2 k: it comes to rest; 1.65 k: both scrolls, to and fro.
        Runner r("chua");
        r.go(0.2);
        const auto f = r.of("V(v1)", 0.15);
        check("chua", "V on one side", f.high, 3.2, 1.0), check("chua", "V on the other", f.low, -3.2, 1.0);
        r.put("R7", "ohms", 2200.0), r.go(0.3);
        const auto g = r.of("V(v1)", 0.02);
        check("chua", "V of swing at 2.2 k", g.high - g.low, 0.0, 0.05);
    }
    {
        Runner r("pi");
        r.go(6.0), check("pi", "Hz", r.of("V(pin)", 5.0).hertz, 1.0, 0.01), check("pi", "mA", 1e3 * r.of("I(D1)", 5.0).high, 4.15, 0.2);
        r.press("S1", true), r.go(4.0), check("pi", "Hz with the button down", r.of("V(pin)", 3.0).hertz, 5.0, 0.05);
    }
    {
        Runner r("nightlight");
        r.go(0.3);
        const double day = r.of("I(D1)").mean;
        r.put("RL1", "lux", 3.0), r.go(0.3);
        check("nightlight", "mA in the dark", 1e3 * r.of("I(D1)").mean, 8.5, 1.0), check("nightlight", "mA by day", 1e3 * day, 1.4, 0.3);
    }
    {
        Runner r("motor");
        r.go(1.0);
        const double some = r.seen("M1", kSpeedRpm);
        r.put("RV1", "turn", 100.0), r.go(1.0);
        const double all = r.seen("M1", kSpeedRpm);
        if (!(some > 0.4 * all && some < 0.95 * all && all > 5000.0)) bad += say(" motor: %.0f and %.0f rpm;", some, all);
    }
    {
        Runner r("bridge");
        r.go(0.9);
        const double there = r.seen("M1", kSpeedRpm);
        r.go(1.3);
        const double back = r.seen("M1", kSpeedRpm);
        check("bridge", "rpm there and back", there + back, 0.0, 0.03 * std::fabs(there));
        if (!(there > 3000.0)) bad += say(" bridge: %.0f rpm;", there);
    }
    {
        Runner r("servo");
        r.go(1.5);
        const double a = r.seen("SV1", kAngle);
        r.put("RV1", "turn", 20.0), r.go(1.5), check("servo", "degrees from 70 % to 20 %", std::fabs(r.seen("SV1", kAngle) - a) * 180.0 / kPi, 90.0, 4.0);
    }
    {
        Runner r("distance");
        r.put("US1", "metres", 1.5), r.go(0.2);
        const double cm = std::atof(r.printed("ESP1").c_str());
        check("distance", "cm", cm, 150.0, 1.0);
    }
    result(bad.empty() && sober == static_cast<int>(examples().size()), "The examples do what they say", say("%d circuits, %d values as in the books; %s%s", static_cast<int>(examples().size()), done, told.c_str(), bad.c_str()));
}

// Looks whether the review finds a mistake, and whether the remedy that it offers helps.
struct Mistakes {
    int         found = 0, mended = 0;
    std::string bad;
    void        look(const char* name, Sheet s, const char* words, double seconds, bool fix, const std::function<bool(const Live&)>& well = nullptr, const std::function<void(Sheet&, Live&)>& play = nullptr) {
        auto run = [&](Live& l) {
            l.window(seconds), l.update(s), l.run(1.5 * seconds, kPatience);
            if (play) play(s, l);
        };
        auto seen = [&](const Live& l) {
            for (const Finding& f : review(l))
                if (f.text.find(words) != std::string::npos) return f;
            return Finding{};
        };
        Live l;
        run(l);
        const Finding f = seen(l);
        if (f.text.empty()) {
            bad += std::string(" ") + name + ": not found (";
            for (const Finding& o : review(l)) bad += o.text + " ";
            bad += ");";
            return;
        }
        ++found;
        if (f.offer.empty() == fix) bad += std::string(" ") + name + (fix ? ": no remedy;" : ": a remedy that is none;");
        if (!fix || f.fix == Finding::Replace) return;
        std::string error;
        if (!mend(s, f, error)) {
            bad += std::string(" ") + name + ": " + error + ";";
            return;
        }
        Live k;
        run(k);
        const Finding again = seen(k);
        bool          good  = again.text.empty() && k.error().empty() && (!well || well(k));
        for (const Finding& o : review(k)) good = good && o.level != Finding::Problem;
        if (!good) {
            bad += std::string(" ") + name + ": the remedy does not help;";
            for (const Finding& o : review(k)) bad += " " + o.text;
        }
        mended += good;
    }
};
}  // namespace
#include "circuit_tests_modules.hpp"
#include "circuit_tests_signals.hpp"
#include "circuit_tests_software.hpp"
#include "circuit_tests_boards.hpp"
#include "circuit_tests_networks.hpp"
#include "circuit_tests_pictures.hpp"
#include "circuit_tests_wifi.hpp"
#include "circuit_tests_tasks.hpp"
#include "circuit_tests_controls.hpp"
#include "circuit_tests_light.hpp"
#include "circuit_tests_letters.hpp"
#include "circuit_tests_cards.hpp"
#include "circuit_tests_infrared.hpp"
#include "circuit_tests_called.hpp"
#include "circuit_tests_changes.hpp"
#include "circuit_tests_linux.hpp"
namespace {

// Mistakes that people make: each is found, and where a remedy is offered it helps.
void testReview() {
    Mistakes     m;
    std::string& bad  = m.bad;
    auto         look = [&](const char* name, Sheet s, const char* words, double seconds, bool fix, const std::function<bool(const Live&)>& well = nullptr, const std::function<void(Sheet&, Live&)>& play = nullptr) {
        m.look(name, std::move(s), words, seconds, fix, well, play);
    };
    auto example = [](const char* key) { return exampleNamed(key)->make(); };
    auto volts   = [](const Live& l, const char* part) { return l.across(placeOf(l.sheet(), part)); };
    auto amps    = [](const Live& l, const char* part) { return l.through(placeOf(l.sheet(), part)); };

    {   // An LED without a resistor
        Draft d("", "");
        d.put(Is::Battery, "BT1", 0, 6), d.put(Is::Led, "D1", 12, 6, 1), d.wire("BT1.+ 0,2 12,2 D1.A"), d.wire("D1.K 12,10 0,10 BT1.-"), d.ground(0, 10);
        look("LED", d.done(), "D1 has burnt out", 0.01, true, [&](const Live& l) { return amps(l, "D1") > 5e-3 && amps(l, "D1") < 0.02; });
    }
    {
        Sheet s = example("led");
        partOf(s, "R1").put("ohms", 150.0);
        look("LED with too small a resistor", s, "D1 carries", 0.5, true, [&](const Live& l) { return amps(l, "D1") > 5e-3 && amps(l, "D1") < 0.02 && l.sheet().parts.size() == 5; });
    }
    {
        Sheet s = example("relay");
        s.erase({partOf(s, "D1").id});
        look("relay without a diode", s, "without a diode", 0.1, true, [&](const Live& l) { return l.limits(placeOf(l.sheet(), "Q1"))[1].most < 7.0; },
             [](Sheet& t, Live& l) { partOf(t, "S1").pressed = true, l.update(t), l.run(0.1, kPatience), partOf(t, "S1").pressed = false, l.update(t), l.run(0.05, kPatience); });
    }
    {
        Sheet s = example("motor");
        s.erase({partOf(s, "D1").id});
        look("motor without a diode", s, "without a diode", 0.02, true);
    }
    {
        Sheet s = example("lowpass");
        partOf(s, "C1") = [&] { Part p = makePart(Is::Electrolytic, partOf(s, "C1").at); p.id = partOf(s, "C1").id, p.name = "C1", p.turn = 3; return p; }();
        partOf(s, "V1").put("low", 5.0);
        look("electrolytic turned round", s, "wrong way round", 0.4, true, [&](const Live& l) { return volts(l, "C1") > 1.0; });
    }
    {
        Draft d("", "");
        d.put(Is::Battery, "BT1", 0, 6), d.put(Is::Resistor, "R1", 12, 6, 1, {{"ohms", 100}}), d.wire("BT1.+ 0,2 12,2 R1.1"), d.wire("R1.2 12,10 0,10 BT1.-"), d.ground(0, 10);
        const Sheet one = d.sheet;
        look("a resistor too small", d.done(), "R1 has to turn", 0.05, true);
        d.sheet = one;
        partOf(d.sheet, "R1").put("ohms", 1000.0);
        d.put(Is::Capacitor, "C1", 18, 6, 1, {{"volts", 6.3}}), d.wire("C1.1 18,2 12,2"), d.wire("C1.2 18,10 12,10");
        look("a capacitor for less", d.done(), "C1 had", 0.05, true);
    }
    {
        Sheet s = example("distance");
        s.erase({partOf(s, "R1").id, partOf(s, "R2").id}), s.join({{24, 10}, {24, 14}}), s.tidy();
        look("5 V on a pin for 3.3 V", s, "It stands 3.3 V", 0.05, true);
    }
    {
        Draft d("", "");
        d.put(Is::Pi5, "PI1", 0, 0).text = "from gpiozero import LED\nm = LED(17)\nm.on()\nfrom signal import pause\npause()\n";
        d.put(Is::Motor, "M1", -16, -1, 0), d.wire("PI1.GPIO17 -16,-5 M1.+"), d.wire("M1.- -16,3 -10,3 -10,-6 PI1.GND"), d.ground(-10, 3);
        look("a motor at a pin", d.done(), "is what it may", 0.05, false);
    }
    {
        Draft d("", "");
        d.put(Is::Pi5, "PI1", 0, 0).text = "from gpiozero import LED\nx = LED(17)\nx.on()\n";
        d.put(Is::Led, "D1", -14, -5, 2), d.put(Is::Resistor, "R1", -20, -1, 1, {{"ohms", 330}}), d.wire("PI1.GPIO17 D1.A"), d.wire("D1.K -20,-5 R1.1"), d.ground(-20, 1);
        Sheet s = d.done();
        look("no common ground", s, "No ground of PI1", 0.05, true);
        partOf(s, "PI1").text += "prnt(1)\n";
        look("a mistake in a program", s, "in line 4", 0.05, false);
    }
    {
        Sheet s = example("motor");
        s.erase({partOf(s, "R1").id, partOf(s, "R2").id});
        look("an open gate", s, "The gate of Q1", 0.02, true, [&](const Live& l) { return std::fabs(l.volts(placeOf(l.sheet(), "Q1"), 1)) < 0.5; });
    }
    {
        Sheet s = example("opamp");
        for (const Part& p : std::vector<Part>(s.parts))
            if (p.is == Is::Label && p.text == "-9V") s.erase({p.id});
        look("a chip without a supply", s, "U1 has no supply", 0.004, false);
    }
    {
        Draft d("", "");
        d.put(Is::Battery, "BT1", 0, 6), d.put(Is::Lamp, "LA1", 8, 6, 1), d.wire("BT1.+ 0,2 8,2 LA1.1"), d.wire("LA1.2 8,10 0,10 BT1.-"), d.wire("4,2 4,10");
        look("a short circuit", d.done(), "short-circuited", 0.01, false);
    }
    {
        Draft d("", "");
        d.put(Is::Battery, "BT1", 0, 6), d.put(Is::Lamp, "LA1", 8, 6, 1), d.wire("BT1.+ 0,2 8,2 LA1.1"), d.wire("LA1.2 8,10 0,10 BT1.-");
        look("no ground symbol", d.done(), "no ground symbol", 0.01, true);
    }
    {
        Draft d("", "");
        d.put(Is::Supply, "V1", -8, 2), d.put(Is::Not, "U1", 0, 0), d.put(Is::Not, "U2", 0, 6), d.put(Is::Resistor, "R1", 10, 3, 1), d.wire("V1.+ -8,0 U1.a"), d.wire("V1.- -8,6 U2.a"), d.wire("U1.out 6,0 10,0 R1.1"), d.wire("U2.out 6,6 6,0"), d.wire("R1.2 10,8 -8,8 -8,6"), d.ground(-8, 8);
        look("two outputs", d.done(), "are joined", 0.001, false);
    }
    {
        Sheet s = example("pi");
        partOf(s, "PI1").put("volts", 4.4);
        look("a weak supply", s, "on its 5 V pin", 0.5, false);
    }
    {   // Cameras: none, one whose ribbon leads nowhere, one that does not fit, and one that looks for a pendulum
        const auto pictures = [](const Live& l) { return l.computer(placeOf(l.sheet(), "PI1"))->program().printed().find("(480, 640") != std::string::npos; };
        Filming    none(Is::Pi4, kPiModel, false, false), loose(Is::Pi5, kPiModel), other(Is::Pi4, kPiModel), swing(Is::Pi4, kPiModel), chip(Is::EspCam, "#include \"esp_camera.h\"\nvoid setup() {}\nvoid loop() {}\n", true, false);
        look("a program without a camera", none.d.done(), "takes pictures, and no camera", 1.0, true, pictures);
        look("a sketch without a camera", chip.d.done(), "takes pictures, and no camera", 0.1, true);
        loose.d.sheet.wires.clear();
        look("a loose ribbon", loose.d.done(), "The ribbon of CAM1", 1.0, true, pictures);
        other.camera().put("camera", 3.0);
        look("a camera of another kind", other.d.done(), "does not fit PI1", 1.0, true, pictures);
        swing.camera().put("scene", 2.0);
        look("no pendulum before the camera", swing.d.done(), "looks for a double pendulum", 0.1, false);
    }
    {
        Sheet s = example("multivibrator");
        partOf(s, "BT1").put("volts", 12.6);
        look("a blinker at 12 V", s, "below its emitter", 1.0, false);
        partOf(s, "BT1").put("volts", 6.0);
        Live l;
        l.window(1.0), l.update(s), l.run(3.0, kPatience);
        for (const Finding& f : review(l)) bad += " the blinker at 6 V: " + f.text;
    }
    result(bad.empty(), "Mistakes are found, and the remedies help", say("%d kinds found, %d of them mended%s", m.found, m.mended, bad.c_str()));
}

// Large circuits work like small ones, and those that are too large are refused in words.
void testLarge() {
    // A thousand emitter followers at one supply: each is as if it were alone.
    const auto follower = [](Rig& r, int k) {
        const int base = 2 + 2 * k, emitter = base + 1;
        r.resistor(1e4 + 10.0 * k, 1, base), r.resistor(1e3, emitter, 0), r.model(Is::Npn, "2N3904", {1, base, emitter}, {{"rise", 1e-3}});
    };
    Rig many;
    many.volts(9.0, 1);
    for (int k = 0; k < 1000; ++k) follower(many, k);
    bool   rests = many.rest();
    double worst = 0.0;
    for (int k = 0; k < 1000; k += 111) {
        Rig one;
        one.volts(many.v(1), 1), one.resistor(1e4 + 10.0 * k, 1, 2), one.resistor(1e3, 3, 0), one.model(Is::Npn, "2N3904", {1, 2, 3}, {{"rise", 1e-3}});
        rests = rests && one.rest();
        worst = std::max({worst, std::fabs(many.v(2 + 2 * k) - one.v(2)), std::fabs(many.v(3 + 2 * k) - one.v(3))});
    }
    result(rests && worst < 1e-6, "A large circuit is like many small ones", say("1000 transistors with %d unknowns: within %.1g V of one alone", many.e.unknowns(), worst));

    // A capacitor is being charged when 1200 Raspberry Pis are put beside it: too many. Then they go again.
    Draft d("", "");
    d.put(Is::Battery, "BT1", 0, 6, 0, {{"volts", 9.0}}), d.put(Is::Resistor, "R1", 6, 0, 0, {{"ohms", 1e4}}), d.put(Is::Capacitor, "C1", 12, 6, 1, {{"farads", 1e-4}});
    d.wire("BT1.+ 0,0 R1.1"), d.wire("R1.2 12,0 C1.1"), d.wire("C1.2 12,12 0,12 BT1.-"), d.ground(0, 12);
    const Sheet s = d.done();
    Live        l, twin;
    for (Live* k : {&l, &twin}) k->window(1.0), k->update(s), k->run(0.4, kPatience);
    Sheet crowd = s;
    for (int i = 0; i < 1200; ++i) {
        Part p = makePart(Is::Pi5, {60 + 40 * (i % 40), 60 * (i / 40)});
        p.name = say("PI%d", i + 1);
        crowd.add(p);
    }
    l.update(crowd);
    const double      went = l.run(0.1, 1.0);
    const std::string why  = l.error();
    review(l);
    const Chart a = bode(crowd, 0, 10.0, 1e3, 11);
    l.update(s);
    for (Live* k : {&l, &twin}) k->run(0.4, kPatience);  // (every change makes a first small step of its own, of less than a microsecond)
    const int    c   = placeOf(s, "C1");
    const double off = std::fabs(l.across(c) - twin.across(c)), closed = 9.0 * (1.0 - std::exp(-twin.time() / 1.0));
    result(d.trouble.empty() && went == 0.0 && why.find("too large to simulate") != std::string::npos && !a.error.empty() && l.error().empty() && std::fabs(l.time() - twin.time()) < 1e-5 && off < 1e-4 && std::fabs(twin.across(c) - closed) < 0.01,
           "Too large a circuit is refused, and goes on when it is small again", say("%s After that %.2f s and %.3f V, as if nothing had happened %s", why.c_str(), l.time(), l.across(c), d.trouble.c_str()));

    // Equations in which everything touches everything: given up, not calculated for ever.
    Lu<double>          lu;
    std::vector<double> g;
    const auto          fill = [&](int n) {
        lu.clear(n), g.assign(1, 0.0);
        for (int i = 1; i <= n; ++i)
            for (int j = 1; j <= n; ++j) {
                const size_t at = static_cast<size_t>(lu.slot(i, j));
                if (g.size() <= at) g.resize(at + 1, 0.0);
                g[at] += i == j ? 2.0 * n : 1.0 / (i + j);
            }
        return lu.factor(g);
    };
    const bool          gave = !fill(600) && lu.dense(), small = fill(3) && !lu.dense();
    std::vector<double> x = {0.0, 6.0 + 1.0 / 3.0 + 0.25, 1.0 / 3.0 + 6.0 + 0.2, 0.25 + 0.2 + 6.0};  // (the sums of the rows: all of them are 1)
    if (small) lu.solve(x);
    result(gave && small && std::fabs(x[1] - 1.0) + std::fabs(x[2] - 1.0) + std::fabs(x[3] - 1.0) < 1e-12, "Equations that are too dense are given up", say("600 unknowns, each with all others; then 3 are solved"));
}

// As many checks at a time as the computer has processors.
class Seats {
public:
    void take() {
        std::unique_lock<std::mutex> lock(door_);
        free_.wait(lock, [this] { return seats_ > 0; });
        --seats_;
    }
    void leave() {
        {
            const std::lock_guard<std::mutex> lock(door_);
            ++seats_;
        }
        free_.notify_one();
    }

private:
    std::mutex              door_;
    std::condition_variable free_;
    unsigned                seats_ = std::max(2u, std::thread::hardware_concurrency());
};

}  // namespace

int main(int argc, char** argv) {
    std::printf("Circuit checks\n");
    std::printf("==============================\n");
    Seats                                 seats;  // (goes after those who sit on them)
    std::vector<std::future<std::string>> checks;
    std::vector<std::pair<std::string, std::function<void()>>> all = {
        {"matrix", testCurves}, {"matrix", testMatrix}, {"resistors", testResistors}, {"charging", testCharging}, {"ringing", testRinging}, {"sine", testSineAndResponse}, {"noise", testNoise}, {"coils", testCoils}, {"lines", testLines},
        {"plates", testPlatesAndWires}, {"diodes", testDiodes}, {"rectifier", testRectifier}, {"transistors", testTransistors}, {"mosfets", testMosfets}, {"opamps", testOpAmps}, {"logic", testTimerAndLogic},
        {"power", testPower}, {"motors", testMotors}, {"relay", testRelayLampFuse}, {"transformers", testTransformers}, {"battery", testBatteryAndHeat}, {"speaker", testSpeakerAndCrystal}, {"python", testPython}, {"sketch", testSketch}, {"programs", testPrograms}, {"greedy", testGreedy}, {"boards", testBoards}, {"limits", testBoardLimits}, {"catalogue", testCatalogue}, {"catalogue", testSearch}, {"catalogue", testSoldValues},
        {"makers", testDiodeSheets}, {"makers", testTransistorSheets}, {"makers", testMosfetSheets}, {"makers", testChipSheets}, {"makers", testPowerSheets}, {"makers", testPinSheets},
        {"random", [] { testRandom(1, false); }}, {"random", [] { testRandom(2, false); }}, {"random", [] { testRandom(3, false); }}, {"random", [] { testRandom(4, true); }}, {"random", [] { testRandomBoards(1); }}, {"sheets", testSheets}, {"moves", testMoves}, {"live", [] { testLive(30, 0); }}, {"live", [] { testLive(30, 100); }}, {"changes", testChanges}, {"changes", testNewValues}, {"changes", testNewParts},
        {"analyses", testAnalyses}, {"windows", testWindows}, {"readings", testReadings}, {"meters", testMeters}, {"energy", testEnergy}, {"spark", testSpark}, {"examples", testExamples}, {"review", testReview},
        {"wires", testWires}, {"modules", [] { testModules(0); }}, {"modules", [] { testModules(1); }}, {"modules", [] { testModules(2); }}, {"modules", testSheetsAside}, {"quick", testQuickBuses}, {"quick", testLongTalks}, {"faults", testBusFaults}, {"faults", testChangesAmid}, {"faults", testStopAmid}, {"bosch", testBosch}, {"mistakes", testBusMistakes}, {"shown", testModuleExamples}, {"shown", testKitExamples}, {"lines", testSerialWires}, {"lines", testSpiWires}, {"lines", testLightWires}, {"lines", testOneWire}, {"lines", testSensorWires},
        {"boards", testPorts}, {"boards", testDimming}, {"boards", testBeside}, {"boards", testAnew}, {"boards", testAlone}, {"boards", testBoardWords}, {"boards", testSideBySide}, {"chip", testInstructions}, {"chip", testOtherInstructions}, {"chip", testChipPorts}, {"chip", testCompiled}, {"files", testFiles},
        {"zero", testZero}, {"linux", testLinux}, {"terminal", testTerminal}, {"adc", testQuickConverter}, {"outside", testOutside},
        {"pendulum", testPendulum}, {"pendulum", testAngles}, {"pendulum", testBalance}, {"networks", testPowers}, {"networks", testAnswers}, {"networks", testDigits}, {"networks", testStages}, {"cameras", testReaders}, {"networks", testLearnedSine}, {"cameras", testWatching},
        {"cameras", testPiCamera}, {"cameras", testEspCamera}, {"memory", testSketchMemory}, {"networks", testSketchNetworks}, {"networks", testMeanwhile}, {"damaged", testDamaged},
        {"libraries", testLanguage}, {"libraries", testNumpy}, {"libraries", testPillow}, {"libraries", [] { testOpenCv(0); }}, {"libraries", [] { testOpenCv(1); }}, {"libraries", [] { testOpenCv(2); }},
        {"kits", [] { testKits(0); }}, {"kits", [] { testKits(1); }}, {"kits", [] { testKits(2); }}, {"kitquick", testQuickKits}, {"kitfaults", testSerialTalks}, {"kitfaults", testKitFaults}, {"kitmistakes", testKitMistakes}, {"large", testLarge}};
    all.insert(all.end(), {{"wifi", testJoining}, {"wifi", testNetworkErrors}, {"wifi", testTransfer}, {"wifi", testWebServer}, {"wifi", testFlask}, {"wifi", testMqtt},
                           {"wifi", testRadios}, {"wifi", testAccessPoint}, {"wifi", testWebSockets}, {"wifi", testTimeAndDatagrams}, {"wifi", testStreams}, {"wifi", testNetworkReview}, {"wifi", testWifiExamples},
                           {"wifi", testRarerLibraries}, {"wifi", testNetworkLibraries}, {"sketches", testSketchLanguage}, {"sketches", testCoreWords}, {"wifi", testAsyncMqtt}, {"wifi", testManyFiles},
                           {"tasks", testCores}, {"tasks", testQueues}, {"tasks", testInterrupts}, {"tasks", testOneAfterAnother}, {"tasks", testWatchdogs}, {"tasks", testSketchSums},
                           {"sleep", testDeepSleep}, {"sleep", testWaking}, {"sleep", testBrownOut}, {"sleep", testSpeed}, {"sleep", testFades}});
    all.insert(all.end(), {{"controls", testKeypad}, {"controls", testKnob}, {"controls", testStick}, {"controls", testMotionSensor}, {"controls", testKeypadLibraries}, {"controls", testKnobLibraries},
                           {"controls", testHandsAndPrograms}, {"controls", testControlMistakes}, {"controls", testControlCircuits}, {"steppers", testSmallStepper}, {"steppers", testDarlingtons}, {"steppers", testChopper},
                           {"steppers", testLargeStepper}, {"steppers", testSteppersEnergy}, {"steppers", testStepperLibraries}, {"faults", testDestroyed},
                           {"light", testCrystals}, {"light", testThreeTogether}, {"light", testColours}, {"light", testItsMeans}, {"light", testItsInstruments}, {"light", testItsNetlist}, {"light", testColourLibraries}, {"light", testColourMistakes},
                           {"light", testColourCircuits},
                           {"letters", testLetterChip}, {"letters", testLetterGlass}, {"letters", testLetterPins}, {"letters", [] { testLetterStrokes(1, 12); }}, {"letters", testLetterLibraries},
                           {"letters", testLetterMistakes}, {"letters", testLetterCircuits},
                           {"cards", testCardController}, {"cards", testCardFiles}, {"cards", testCardCut}, {"cards", testCardPrograms}, {"cards", testCardMachineCode},
                           {"cards", [] { testCardEdges(0); }}, {"cards", [] { testCardEdges(1); }}, {"cards", [] { testCardEdges(2); }},
                           {"cards", [] { testCardWires(0); }}, {"cards", [] { testCardWires(1); }}, {"cards", [] { testCardWires(2); }},
                           {"cards", [] { testCardPulled(0); }}, {"cards", [] { testCardPulled(1); }}, {"cards", [] { testCardPulled(2); }}, {"cards", testCardMistakes},
                           {"cards", [] { testCardLab(false); }}, {"cards", [] { testCardLab(true); }}, {"cards", testCardExamples}, {"cards", testCardPictures},
                           {"infrared", testRayLanguages}, {"infrared", testRayReceiver}, {"infrared", testRayLamp}, {"infrared", testRayArduino}, {"infrared", testRayLibraries}, {"infrared", testRayTimers}, {"infrared", testRayHints}, {"infrared", testRaySwitching}, {"infrared", testRayExamples}, {"infrared", testRayChip}, {"infrared", testRayMeanwhile},
                           {"called", testCalledArduinos}, {"called", testCalledOthers}, {"called", testCalledMicroPython}, {"called", testCalledChip}, {"called", testCalledHints}, {"called", testCalledLife},
                           {"called", testCalledCircuits},
                           {"changes", [] { testChangedMeanwhile(0, 4); }}, {"changes", [] { testChangedMeanwhile(4, 7); }}, {"changes", [] { testChangedMeanwhile(7, 10); }}});
    for (const char* key : {"words", "flow", "redir", "words2", "syntax", "jobs"}) all.push_back({"shell", [key] { testSession(key); }});
    for (const char* key : {"files", "text", "system", "work", "size", "id4", "id5", "id0"}) all.push_back({"commands", [key] { testSession(key); }});
    all.push_back({"commands", testScreen});
    for (const char* key : {"python", "sealed", "own", "own2", "own3", "own4"}) all.push_back({"scripts", [key] { testSession(key); }});
    for (const char* key : {"boot", "units", "again", "linux"}) all.push_back({"services", [key] { testSession(key); }});
    all.insert(all.end(), {{"web", [] { testSession("net"); }},
                           {"web", [] { testSession("web"); }}, {"gpio", [] { testSession("pins"); }}, {"gpio", [] { testSession("i2c"); }}});
    std::set<std::string> wanted(argv + 1, argv + argc);  // some of them alone: circuit_tests.exe diodes noise
    const bool            times = wanted.erase("times") > 0;  // how long each took
    gTable = wanted.count("makers") > 0;
    for (const std::string& name : wanted) {
        if (std::any_of(all.begin(), all.end(), [&](const auto& one) { return one.first == name; })) continue;
        std::printf("There is no check called '%s'. There are:", name.c_str());
        std::set<std::string> told;
        for (const auto& one : all)
            if (told.insert(one.first).second) std::printf(" %s", one.first.c_str());
        std::printf("\n");
        return 1;
    }
    if (!wanted.empty()) all.erase(std::remove_if(all.begin(), all.end(), [&](const auto& one) { return wanted.count(one.first) == 0; }), all.end());
    checks.resize(all.size());
    std::vector<size_t> order(all.size());  // the longest begin first: nobody has to wait for them at the end
    std::iota(order.begin(), order.end(), size_t{0});
    const auto quick = [&](size_t k) {
        static const char* const kLong[] = {"kitquick", "catalogue", "energy", "shown", "quick", "examples", "lines", "kitmistakes", "kitfaults", "programs", "greedy"};
        return std::find(std::begin(kLong), std::end(kLong), all[k].first) - std::begin(kLong);
    };
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return quick(a) < quick(b); });
    for (const size_t k : order) {
        checks[k] = std::async(std::launch::async, [check = all[k].second, name = all[k].first, times, &seats] {
            std::string report;
            tReport = &report;
            seats.take();
            const auto begin = std::chrono::steady_clock::now();
            check();
            seats.leave();
            if (times) report += say("         (%s: %.1f s)\n", name.c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
            return report;
        });
    }
    for (std::future<std::string>& c : checks) {
        std::printf("%s", c.get().c_str());
        std::fflush(stdout);  // (if a later check crashes, the log still shows how far it got)
    }
    std::printf("==============================\n");
    if (gFailures == 0) std::printf("All checks passed.\n");
    else std::printf("%d check(s) FAILED.\n", gFailures.load());
    return gFailures == 0 ? 0 : 1;
}
