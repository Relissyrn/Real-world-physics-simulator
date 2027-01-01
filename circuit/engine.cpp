// =============================================================================
//  circuit/engine.cpp  -  the engine that runs a circuit (see engine.hpp)
// =============================================================================
#include "engine.hpp"
#include "curves.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

constexpr double kGamma = 0.58578643762690495;                          // 2 - sqrt(2): where the step's middle stage is
constexpr double kNear  = 1.0 / (kGamma * (2.0 - kGamma));              // the weights of the last stage
constexpr double kFar   = (1.0 - kGamma) * (1.0 - kGamma) * kNear;
constexpr double kErr   = -0.040440114519881;                           // (-3g² + 4g - 2) / (12 (2 - g)): the error's constant
constexpr double kLeak  = 1e-12;                                        // S: from every net to ground, as over dusty air
constexpr double kSpark = 8000.0, kArc = 0.01;                            // V, S: a spark jumps over the 2.54 mm to the next pin
constexpr double kStray = 1e-13;                                        // F: likewise
constexpr double kSharp = 1e-10;                                        // s: so exactly is the moment found when a chip notices something
constexpr double kEndless = 1e8;                                       // V: no part but an ideal amplifier that feeds itself gets there
constexpr size_t kWays  = 128;                                          // in which a device can jump: see Device::jumped
constexpr int    kMostTold = 1000;                                      // unknowns: for larger circuits it is not kept what each jump has changed
constexpr int    kMostRough = 40;                                       // steps after a jump that are taken as abrupt without a look

}  // namespace

void Engine::clear() {
    devices_.clear();
    rows_.clear();
    agents_.clear();
    nets_ = n_ = locals_ = air_ = 0;
    curved_ = false;
    t_ = h_ = next_ = 0.0;
    jump_ = true;
    forgive();
}

int Engine::add(std::unique_ptr<Device> device, const std::vector<int>& nets) {
    rows_.resize(air_);
    device->base = air_;
    device->pins = static_cast<int>(nets.size());
    rows_.insert(rows_.end(), nets.begin(), nets.end());
    rows_.insert(rows_.end(), device->unknowns(), -1);  // (numbered by build())
    air_ = static_cast<int>(rows_.size());
    devices_.push_back(std::move(device));
    return count() - 1;
}

bool Engine::build(int nets) {
    nets_   = nets;
    n_      = nets;
    rows_.resize(air_);
    for (int i = 1; i <= nets; ++i) rows_.push_back(i);
    locals_ = static_cast<int>(rows_.size());
    curved_ = false;
    habits_.assign(kWays * devices_.size() + 1, Habit{});
    jumper_ = habits_.size() - 1, leap_ = false, run_ = -1;
    least_.assign(nets + 1, accuracy.volts);
    steers_.assign(nets + 1, 1);
    ease_.assign(nets + 1, 1.0);
    owner_.clear();
    for (int i = 0; i < count(); ++i) {
        Device& d = *devices_[i];
        for (int k = 0; k < d.unknowns(); ++k) {
            rows_[d.base + d.pins + k] = ++n_;
            const Unknown u = d.unknown(k);
            least_.push_back(u.least);
            steers_.push_back(u.steers ? 1 : 0);
            ease_.push_back(1.0);
            owner_.push_back(i);
        }
        curved_ = curved_ || d.curved;
    }
    // Which nets hang together? Where ground is not among them, the lowest gets a firm tie to it: no current can flow
    // there, as there is no way back, but it says what the others' voltages are measured from.
    std::vector<int> group(nets + 1);
    for (int i = 0; i <= nets; ++i) group[i] = i;
    auto root = [&](int i) {
        while (group[i] != i) i = group[i] = group[group[i]];
        return i;
    };
    auto join = [&](int a, int b) { group[std::max(root(a), root(b))] = std::min(root(a), root(b)); };
    for (auto& d : devices_) {
        if (d->grounded() && d->pins > 0) join(rows_[d->base], 0);
        for (int k = 1; k < d->pins; ++k)
            for (int other = 0; other < k; ++other)
                if (d->side(k) == d->side(other)) {
                    join(rows_[d->base + k], rows_[d->base + other]);
                    break;
                }
    }
    leak_.assign(nets + 1, kLeak);
    for (int i = 1; i <= nets; ++i)
        if (root(i) == i) leak_[i] = 1.0;
    // (A computer that floats is measured from its own ground, not from a pin that goes up and down.)
    for (auto& d : devices_) {
        int at = 0;
        if (d->anchors())
            for (int k = 0; k < d->pins && at == 0; ++k) at = root(rows_[d->base + k]);
        const bool here = at > 0 && leak_[at] == 1.0;
        if (here) leak_[at] = kLeak;
        d->anchor(here);
    }
    lu_.clear(tooLarge() ? 0 : n_);
    acLu_.clear(lu_.size());
    diagonal_.assign(nets + 1, 0);
    if (!tooLarge()) {
        for (int i = 1; i <= nets; ++i) diagonal_[i] = lu_.slot(i, i);
        for (auto& d : devices_) {
            Plan p(lu_, rows_.data() + d->base);
            d->plan(p);
        }
        for (int s = 1; s < lu_.slots(); ++s) acLu_.slot(lu_.slotRow(s), lu_.slotCol(s));
    }
    for (std::vector<double>* v : {&g_, &c_, &j_, &airG_, &airC_}) v->assign(lu_.slots(), 0.0);
    if (!tooLarge())
        for (int i = 1; i <= nets; ++i) airG_[diagonal_[i]] += leak_[i], airC_[diagonal_[i]] += kStray;
    for (std::vector<double>* v : {&x_, &xm_, &x1_, &xBefore_, &r_, &size_, &blur_, &peak_}) v->assign(n_ + 1, 0.0);
    for (std::vector<double>* v : {&f0_, &q0_, &fm_, &qm_, &f1_, &q1_, &star_, &amps_}) v->assign(locals_, 0.0);
    forgive();
    return !tooLarge();
}

// Every device's currents and charges at x, and how they change with it.
void Engine::load(const std::vector<double>& x, double t, bool still) {
    std::copy(airG_.begin(), airG_.end(), g_.begin());
    std::copy(airC_.begin(), airC_.end(), c_.begin());
    std::fill(f1_.begin(), f1_.end(), 0.0);
    std::fill(q1_.begin(), q1_.end(), 0.0);
    Load l;
    l.x      = x.data();
    l.g      = g_.data();
    l.c      = c_.data();
    l.t      = t;
    l.source = source_;
    l.still  = still;
    for (auto& d : devices_) {
        l.row = rows_.data() + d->base;
        l.f   = f1_.data() + d->base;
        l.q   = q1_.data() + d->base;
        d->load(l);
    }
    limited_ = l.limited;
    // The air: a little leaks through it, and each net is a small capacitor.
    const double *at = x.data(), *leak = leak_.data();
    double *      f = f1_.data() + air_ - 1, *q = q1_.data() + air_ - 1;
    for (int i = 1; i <= nets_; ++i) {
        f[i] = leak[i] * at[i];
        q[i] = kStray * at[i];
        if (std::fabs(at[i]) > kSpark) {
            f[i] += kArc * (at[i] - std::copysign(kSpark, at[i]));
            g_[diagonal_[i]] += kArc;
        }
    }
}

void Engine::sum(double a, double shunt) {
    std::fill(r_.begin(), r_.end(), 0.0);
    std::fill(size_.begin(), size_.end(), 0.0);
    const double *f1 = f1_.data(), *q1 = q1_.data(), *star = star_.data();  // (this is a fifth of all the work: the compiler shall see that they stay where they are)
    const int*    row = rows_.data();
    double *      r = r_.data(), *size = size_.data();
    for (int k = 0; k < locals_; ++k) {
        const double f = a != 0.0 ? f1[k] + a * (q1[k] - star[k]) : f1[k];
        const int    i = row[k];
        r[i] += f;
        size[i] += std::fabs(f);
    }
    if (shunt > 0.0)
        for (int i = 1; i <= nets_; ++i) r_[i] += shunt * x1_[i];
    r_[0] = 0.0;
}
// Small changes of the voltages are not enough: near a junction that rides at a kilovolt, a change that is nothing to the
// kilovolt is everything to its current. So the currents at each net must also cancel, measured by their own size. Or as well
// as they can: a voltage is known to its last digit only, and that digit across a milliohm, or on a farad within a
// microsecond, is a current too.
bool Engine::balanced() {
    auto within = [&](double digit) {
        for (int i = 1; i <= n_; ++i)
            if (std::fabs(r_[i]) > 1e-4 * size_[i] + 1e-9 + digit * blur_[i]) return false;
        return true;
    };
    std::fill(blur_.begin(), blur_.end(), 0.0);
    if (within(0.0)) return true;
    for (int s = 1; s < lu_.slots(); ++s) blur_[lu_.slotRow(s)] += std::fabs(j_[s] * x1_[lu_.slotCol(s)]);
    return within(1e-15);
}

void Engine::forgive() {
    error_.clear();
    if (tooLarge()) error_ = "This circuit is too large to simulate: it has " + std::to_string(n_) + " unknown voltages and currents, and " + std::to_string(kMostUnknowns) + " are the most.";
    errorNet_    = 0;
    errorDevice_ = -1;
}

void Engine::fail(const std::string& what) {
    error_       = lu_.dense() ? "This circuit is too closely connected to simulate: too many of its nets touch each other." : what;
    endless_     = false;
    const int u  = lu_.stuck();
    errorNet_    = u <= nets_ ? u : 0;
    errorDevice_ = u > nets_ ? owner_[u - nets_ - 1] : -1;
}

// Solves f(x) + a (q(x) - star) = 0 for x1_, from the guess that is in it. a = 0: a point at rest.
bool Engine::newton(double a, double t, bool still, int most, double shunt) {
    constexpr double nothing = 1e-5;  // of the tolerance: then the currents add up as exactly as if one had gone on
    auto small = [&](double share) {
        for (int i = 1; i <= n_; ++i)
            if (std::fabs(r_[i]) > share * (accuracy.relative * std::max(peak_[i], std::fabs(x1_[i])) + least_[i])) return false;
        return true;
    };
    load(x1_, t, still);
    sum(a, shunt);
    bool even = false;  // the currents cancel at every net
    for (int round = 0; round < most; ++round) {
        const bool limited = limited_;
        for (size_t s = 0; s < j_.size(); ++s) j_[s] = g_[s] + a * c_[s];
        if (shunt > 0.0)
            for (int i = 1; i <= nets_; ++i) j_[diagonal_[i]] += shunt;
        j_[0] = 0.0;
        if (round > 8) lu_.replan();  // (slow to settle: perhaps the order of elimination has become a poor one)
        if (!lu_.factor(j_)) return false;
        lu_.solve(r_);
        ++rounds_;
        if (even && small(nothing)) return true;  // the currents cancel, and what is left to do is nothing: it need not be done
        // Still not there: it may be going to and fro between two points, each of which leads to the other. Half a step breaks that.
        const double part = round > 14 && round % 3 != 0 ? 0.5 : 1.0;
        for (int i = 1; i <= n_; ++i) {
            if (!std::isfinite(r_[i])) return false;
            x1_[i] -= part * r_[i];
        }
        const bool near = part == 1.0 && !limited && small(0.1);
        load(x1_, t, still);
        sum(a, shunt);
        if (curved_ || round > 0) {
            even = !limited_ && balanced();
            if (near && even) return true;
            if (even) {
                // Is what is left to do nothing? Where the currents cancel, no curve has bent much on the way here: so the
                // elimination that is there can tell.
                rest_ = r_;
                lu_.solve(r_);
                if (small(nothing)) return true;
                r_ = rest_;
            }
        } else {
            // Straight lines are solved in one go; look only whether the elimination was exact enough.
            rest_ = r_;
            lu_.solve(r_);
            if (small(0.1)) return true;
            r_ = rest_;
            lu_.replan();
        }
    }
    return false;
}

// The same by detours, if it does not get there directly.
bool Engine::solve(double a, double t, bool still, int most) {
    const std::vector<double> guess = x1_;
    std::vector<double>       good;
    source_ = 1.0;
    if (newton(a, t, still, most, 0.0)) return true;
    // With a conductance from every net to ground, which is then taken away bit by bit.
    for (bool fromNothing : {false, true}) {
        if (fromNothing) std::fill(x1_.begin(), x1_.end(), 0.0);
        else x1_ = guess;
        double shunt = 1.0, factor = 0.1;
        if (!newton(a, t, still, most, shunt)) continue;
        good = x1_;
        while (factor < 0.9) {
            const double less = shunt * factor < 1e-13 ? 0.0 : shunt * factor;
            if (newton(a, t, still, most, less)) {
                if (less == 0.0) return true;
                good   = x1_;
                shunt  = less;
                factor = std::max(0.01, factor * factor);
            } else {
                x1_    = good;
                factor = std::sqrt(factor);
            }
        }
    }
    // With the sources turned up from nothing.
    std::fill(x1_.begin(), x1_.end(), 0.0);
    good = x1_;
    double level = 0.0, more = 0.05;
    source_ = 0.0;
    if (newton(a, t, still, most, 0.0)) {
        while (more > 1e-6) {
            source_ = std::min(1.0, level + more);
            if (newton(a, t, still, most, 0.0)) {
                if (source_ == 1.0) return true;
                good  = x1_;
                level = source_;
                more *= 1.6;
            } else {
                x1_ = good;
                more *= 0.3;
            }
        }
    }
    source_ = 1.0;
    return false;
}

View Engine::view(double t1, double tm, const std::vector<double>& xm, const std::vector<double>& x1) const {
    View v;
    v.t0 = t_;
    v.tm = tm;
    v.t1 = t1;
    v.x0 = x_.data();
    v.xm = xm.data();
    v.x1 = x1.data();
    return v;
}

// An implicit Euler step: it needs nothing of the past but the charges.
bool Engine::euler(double h, const std::vector<double>* change) {
    const double a = 1.0 / h;
    star_ = q0_;
    bool there = false;
    if (change && change->size() == x_.size()) {
        for (size_t i = 0; i < x_.size(); ++i) x1_[i] = x_[i] + (*change)[i];
        there = newton(a, t_ + h, false, 10, 0.0);
        if (!there) recall();
    }
    if (!there) {
        x1_ = x_;
        if (!solve(a, t_ + h, false, 60)) return false;
    }
    xm_ = x1_;
    for (int k = 0; k < locals_; ++k) amps_[k] = f1_[k] + a * (q1_[k] - star_[k]);
    return true;
}

bool Engine::trBdf2(double h) {
    const double a = 2.0 / (kGamma * h);
    for (int k = 0; k < locals_; ++k) star_[k] = q0_[k] - f0_[k] / a;
    const double ahead = h_ > 0.0 ? kGamma * h / h_ : 0.0;
    for (int i = 1; i <= n_; ++i) x1_[i] = x_[i] + (steers_[i] ? ahead * (x_[i] - xBefore_[i]) : 0.0);
    if (!newton(a, t_ + kGamma * h, false, 12, 0.0)) return false;
    xm_ = x1_;
    fm_ = f1_;
    qm_ = q1_;
    for (int k = 0; k < locals_; ++k) star_[k] = kNear * qm_[k] - kFar * q0_[k];
    for (int i = 1; i <= n_; ++i) x1_[i] = xm_[i] + (steers_[i] ? (xm_[i] - x_[i]) * ((1.0 - kGamma) / kGamma) : 0.0);
    if (!newton(a, t_ + h, false, 12, 0.0)) return false;
    for (int k = 0; k < locals_; ++k) amps_[k] = f1_[k] + a * (q1_[k] - star_[k]);
    return true;
}

// The error of the step just taken: 1 is what is allowed. (It comes from the third derivative of the charges, which the
// currents at the three points give.)
double Engine::errorOf(double h) {
    const double a = 2.0 / (kGamma * h), k = 2.0 * kErr * h * a;
    std::fill(r_.begin(), r_.end(), 0.0);
    for (int n = 0; n < locals_; ++n) r_[rows_[n]] += k * (f0_[n] / kGamma - fm_[n] / (kGamma * (1.0 - kGamma)) + f1_[n] / (1.0 - kGamma));
    r_[0] = 0.0;
    lu_.solve(r_);
    return worst();
}

void Engine::ease(const std::vector<int>& nets) {
    static constexpr double kEase[3] = {1.0, 30.0, 1000.0};
    for (int i = 1; i <= nets_ && i < static_cast<int>(nets.size()); ++i) ease_[static_cast<size_t>(i)] = kEase[std::clamp(nets[static_cast<size_t>(i)], 0, 2)];
}
double Engine::worst() const {
    double most = 0.0;
    for (int i = 1; i <= n_; ++i)
        if (steers_[i]) most = std::max(most, std::fabs(r_[i]) / (accuracy.relative * ease_[i] * std::max(peak_[i], std::fabs(x1_[i])) + least_[i]));
    return most;
}

// What dies away much quicker than the step is long counts as little as it lasts: the error once more through the equations.
double Engine::lastingError(double h) {
    const double a = 2.0 / (kGamma * h);
    std::fill(blur_.begin(), blur_.end(), 0.0);
    for (int s = 1; s < lu_.slots(); ++s) blur_[lu_.slotRow(s)] += a * c_[s] * r_[lu_.slotCol(s)];
    r_.swap(blur_);
    r_[0] = 0.0;
    lu_.solve(r_);
    return worst();
}

bool Engine::step(double until) {
    if (!error_.empty() || until <= t_) return false;
    const Dust   swept;
    const double finest = accuracy.finest(), sharp = std::min(finest, kSharp), tiny = std::max(1e-12, 32.0 * 2.3e-16 * std::fabs(t_));
    const double loose  = std::max(sharp, 1e-6 * accuracy.longest);  // the most that matters in this picture
    double longest = accuracy.longest, limit = std::max(until, t_ + tiny);
    for (auto& d : devices_) {
        longest        = std::min(longest, d->longestStep());
        const double b = d->nextBreak(t_);
        // (Moments that differ by a rounding only are one: in a step of nearly nothing the currents would be rounding too.)
        if (b > t_) limit = std::min(limit, std::max(b, t_ + tiny));
    }
    for (auto& d : devices_) d->finest = finest;
    // Programs that need not look at anything before they act can say now when that will be.
    for (const Acting& p : agents_) {
        limit = std::min(limit, std::max(p.agent->run(View{}, limit), t_ + tiny));
        if (p.agent->waits() && p.agent->clock() <= t_ + tiny) return false;
    }
    Habit&     habit = habits_[jumper_];
    const bool leap  = std::exchange(leap_, false) && !jump_, tells = (jump_ || leap) && jumper_ % kWays != 0 && n_ <= kMostTold;
    // What followed this jump the last time was too abrupt for the trapezoidal rule, some steps long: then they are Euler's at once.
    const bool rough = !jump_ && !leap && !soft_ && run_ >= 0 && run_ < habit.rough;
    double h      = jump_ ? (habit.closest > 0.0 ? std::min(habit.closest, finest) : finest) : rough ? finest : std::clamp(next_, soft_ ? 0.0 : finest, longest);
    double end    = limit;
    double grow   = 1.0;
    int    cuts   = 0;
    bool   close  = false, abrupt = false;
    double middle = 0.0, error = 0.0;
    for (int tries = 0;; ++tries) {
        // Up to the limit exactly, if it is near; and no crumbs before it.
        double t1 = t_ + h;
        if (t1 >= end - 0.02 * h) t1 = end;
        else if (t_ + 2.0 * h > end) t1 = 0.5 * (t_ + end);
        h = t1 - t_;
        // Right after a jump the voltages race to where it leads them. The steps are then too short to be measured, and the
        // trapezoidal rule would swing past the goal by some percent: Euler's never does.
        const bool plain = jump_ || soft_ || rough, ok = plain ? euler(h, tells ? &habit.change[leap] : nullptr) : trBdf2(h);
        if (!ok) {
            recall();
            h *= 0.2;
            grow = 0.5;
            if (h < 1e-5 * sharp || h < 0.1 * tiny || tries > 80) {
                fail("No voltages and currents satisfy all the parts at once here.");
                return false;
            }
            continue;
        }
        middle = plain ? t1 : t_ + kGamma * h;
        double factor = 10.0;
        if (!plain) {
            double e = errorOf(h);
            if (e > 1.0 && since_ < 6) {
                const double lasting = lastingError(h);
                if (lasting <= 1.0 && e > 10.0) {  // (so much would swing the trapezoidal rule past the goal)
                    soft_ = true;
                    continue;
                }
                if (lasting <= 1.0) e = lasting;
            } else if (e > 1e-3 && since_ < 6) {
                e = std::min(e, lastingError(h));  // (what is over does not keep the next step short)
            }
            factor = e > 0.0 ? std::clamp(0.9 / std::cbrt(e), 0.1, 10.0) : 10.0;
            error  = e;
            if (e > 1.0 && h > 1.05 * finest) {
                h    = std::max(finest, h * std::min(factor, 0.7));
                grow = 1.0;
                continue;
            }
            // The shortest step is taken as it is. But where a jump goes on by itself, as in a transistor that lets go when the
            // last of its charge has left it, the trapezoidal rule swings far past the goal, and Euler's does not.
            if (e > 10.0 && since_ < 6) {
                soft_ = abrupt = true;
                continue;
            }
        }
        // Did a chip notice something in between? Then the step ends there.
        double when = kNever, slack = kNever;
        bool   some = false;
        View   v    = view(t1, middle, xm_, x1_);
        for (auto& d : devices_) {
            if (d->burnt) continue;  // (what is destroyed notices nothing any more: its supply would be news in every step)
            v.row = rows_.data() + d->base;
            const double at = d->crossing(v);
            if (at > t1) continue;
            const double least = std::min(loose, d->slack());
            some               = true;
            // (In a jump the way between is not to be seen: one knows only that it is somewhere there.)
            if (jump_ || leap ? h > 2.6 * least : at < t1 - least) when = std::min(when, at), slack = std::min(slack, least);
        }
        if (when < t1 && cuts < 20) {
            // (Look closer: there, or where nothing is to be seen by steps of ten.)
            end   = t_ + (jump_ || leap ? std::max(0.1 * h, 0.5 * slack) : std::max(when - t_, tiny) + 0.3 * slack);
            h     = end - t_;
            close = jump_;
            if (leap) habit.shy = 20;
            ++cuts;
            continue;
        }
        // Does a program want to act in between? The programs go on side by side, each no further than the others.
        double act  = kNever;
        int    idle = 0;
        View   look = v;
        if (jump_) look.x0 = look.xm = look.x1;  // (after a jump they see at once where it leads, not a slope)
        while (!agents_.empty() && idle < 8) {
            double least = kNever;
            Acting next{};
            for (const Acting& p : agents_)
                if (p.agent->clock() < least) least = p.agent->clock(), next = p;
            const double stop = std::min(act, t1);
            if (least >= stop) break;
            double       other = kNever;
            for (const Acting& p : agents_)
                if (p.agent != next.agent) other = std::min(other, p.agent->clock());
            look.row = rows_.data() + devices_[next.device]->base;
            act      = std::min(act, next.agent->run(look, std::min(stop, other + 2e-6)));
            idle     = next.agent->clock() > least ? 0 : idle + 1;  // (one that gets nowhere does not hold up the rest)
        }
        if (act < t1 - tiny && cuts < 40) {
            end = std::max(act, t_ + tiny);
            h   = end - t_;
            ++cuts;
            continue;
        }
        if (jump_ && close) {
            habit.closest = h;
        } else if (jump_ && habit.closest > 0.0) {
            close = h < finest;
            if (!some && !cuts) habit.closest = habit.closest < 0.05 * finest ? 10.0 * habit.closest : 0.0;
        }
        next_ = std::min(longest, h * std::min(factor, grow < 1.0 ? 1.0 : 10.0));
        if (jump_) {
            leap_ = close && habit.shy == 0;
            if (habit.shy > 0) --habit.shy;
            next_ = leap_ ? finest : std::min(longest, close ? 4.0 * h : 10.0 * finest);
        } else if (abrupt || rough) {
            next_ = finest;  // (and the one after it is looked at again)
        } else if (soft_) {
            next_ = std::min(longest, std::max(next_, 4.0 * h));
        }
        soft_ = (jump_ ? close : soft_) && h < finest && !abrupt;
        // The step counts.
        if (tells) {
            habit.change[leap].resize(x_.size());
            for (size_t i = 0; i < x_.size(); ++i) habit.change[leap][i] = x1_[i] - x_[i];
        }
        h_ = jump_ || abrupt ? 0.0 : h;  // (no slope to go on with)
        xBefore_.swap(x_);
        x_ = x1_;
        f0_ = f1_;
        q0_ = q1_;
        v.x0 = xBefore_.data();
        const double keep = std::exp(-h / (300.0 * accuracy.longest));
        for (int i = 1; i <= n_; ++i) peak_[i] = std::max(peak_[i] * keep, std::fabs(x_[i]));
        t_ = t1;
        ++steps_;
        for (int i = 1; i <= nets_; ++i) {
            if (std::fabs(x_[i]) > kSpark) spark_ = i;
            if (std::fabs(x_[i]) < kEndless) continue;
            fail("The voltages grow without end here.");
            errorNet_ = i, errorDevice_ = -1, endless_ = true;
            return false;
        }
        since_ = jump_ || abrupt ? 0 : std::min(since_ + 1, 1000);
        if (jump_) {
            run_ = 0;
        } else if (run_ >= 0) {
            if ((abrupt || rough) && run_ < kMostRough) {
                ++run_;
            } else {
                // (One less after a step that was as smooth as can be: so it finds out when fewer are enough.)
                habit.rough = abrupt || rough ? kMostRough : error < 0.1 && run_ > 0 ? run_ - 1 : run_;
                run_        = -1;
            }
        }
        jump_  = false;
        for (size_t k = 0; k < devices_.size(); ++k) {
            Device& d = *devices_[k];
            v.row     = rows_.data() + d.base;
            if (d.accept(v, amps_.data() + d.base)) jump_ = true, jumper_ = kWays * k + static_cast<size_t>(d.jumped) % kWays;
        }
        // What changed keeps its voltages, not its charges: a transistor that has just burnt through holds none any more, and
        // what was in it must not be pressed into the circuit within the next, tiny step.
        if (jump_) recall(), q0_ = q1_;
        return true;
    }
}

bool Engine::start(double t, const std::vector<std::vector<double>>& from) {
    const Dust swept;
    t_ = t;
    h_ = next_ = 0.0;
    jump_ = true;
    habits_.assign(kWays * devices_.size() + 1, Habit{});
    jumper_ = habits_.size() - 1, leap_ = false, run_ = -1;
    forgive();
    steps_ = rounds_ = 0;
    spark_  = 0;
    source_ = 1.0;
    for (std::vector<double>* v : {&x_, &xBefore_, &f0_, &q0_, &peak_, &amps_}) std::fill(v->begin(), v->end(), 0.0);
    // Each device by itself first: the charges that it holds at its voltages. Those that follow the others come last.
    std::vector<double> x, f, g(g_.size(), 0.0), c(c_.size(), 0.0);
    std::vector<int>    row, order;
    for (int late = 0; late < 2; ++late)
        for (int i = 0; i < count(); ++i)
            if (devices_[i]->follows() == (late == 1)) order.push_back(i);
    for (int i : order) {
        Device&   d = *devices_[i];
        const int m = d.pins + d.unknowns();
        x.assign(m + 1, 0.0);
        row.resize(m);
        for (int k = 0; k < m; ++k) row[k] = k + 1;
        if (i < static_cast<int>(from.size()) && static_cast<int>(from[i].size()) == m) {
            std::copy(from[i].begin(), from[i].end(), x.begin() + 1);
            d.suit(x.data() + 1);
        } else {
            d.rest(x.data() + 1);
            for (int k = 0; d.follows() && k < d.pins; ++k) x[k + 1] = x_[rows_[d.base + k]];
        }
        for (int k = 0; k < m; ++k)
            if (rows_[d.base + k] > 0 && x[k + 1] != 0.0) x_[rows_[d.base + k]] = x[k + 1];  // a first guess
        if (tooLarge()) continue;
        Load l;
        l.x   = x.data();
        l.row = row.data();
        l.g   = g.data();
        l.c   = c.data();
        l.t   = t;
        for (int round = 0; round < 100; ++round) {
            f.assign(m, 0.0);
            std::fill(q0_.begin() + d.base, q0_.begin() + d.base + m, 0.0);
            l.f       = f.data();
            l.q       = q0_.data() + d.base;
            l.limited = false;
            d.load(l);
            if (!l.limited) break;
        }
    }
    if (!from.empty())
        for (int i = 1; i <= nets_; ++i) q0_[air_ + i - 1] = kStray * x_[i];
    return !tooLarge();
}

// Junctions remember where the last round of Newton's method was, to go up their curves in bearable steps. After a try that
// led nowhere they must forget that place, or the next one goes astray as well, however short it is.
void Engine::recall() {
    for (int round = 0; round < 100; ++round) {
        load(x_, t_, false);
        if (!limited_) break;
    }
}

void Engine::refresh() {
    forgive();
    if (tooLarge()) return;
    std::vector<double> x;
    for (const auto& d : devices_) {
        const int m = d->pins + d->unknowns();
        x.resize(static_cast<size_t>(m));
        for (int k = 0; k < m; ++k) x[static_cast<size_t>(k)] = x_[rows_[d->base + k]];
        d->suit(x.data());
        for (int k = d->pins; k < m; ++k) x_[rows_[d->base + k]] = x[static_cast<size_t>(k)];
    }
    recall();
    f0_   = f1_;
    q0_   = q1_;
    jump_ = true, jumper_ = habits_.size() - 1;
    habits_.back() = Habit{};
}

bool Engine::rest() {
    const Dust swept;
    forgive();
    if (tooLarge()) return false;
    x1_ = x_;
    // Chips that are either on or off may find that the voltages ask for the other: then once more.
    for (int round = 0; round < 40; ++round) {
        if (!solve(0.0, t_, true, 100)) {
            fail("No voltages and currents satisfy all the parts at once.");
            return false;
        }
        View v = view(t_, t_, x1_, x1_);
        bool other = false;
        for (auto& d : devices_) {
            v.row = rows_.data() + d->base;
            if (d->settle(v)) other = true;
        }
        if (!other) break;
    }
    x_    = x1_;
    f0_   = f1_;
    q0_   = q1_;
    amps_ = f1_;
    for (int i = 1; i <= n_; ++i) peak_[i] = std::max(peak_[i], std::fabs(x_[i]));
    h_    = 0.0;
    jump_ = true, jumper_ = habits_.size() - 1;
    return true;
}

double Engine::watts(int device) const {
    const Device& d = *devices_[device];
    double        p = 0.0;
    for (int k = 0; k < d.pins; ++k) p += x_[rows_[d.base + k]] * amps_[d.base + k];
    return p;
}

double Engine::airWatts() const {
    double p = 0.0;
    for (int k = air_; k < locals_; ++k) p += x_[rows_[k]] * amps_[k];
    return p;
}

std::vector<double> Engine::local(int device) const {
    const Device&       d = *devices_[device];
    std::vector<double> v(d.pins + d.unknowns());
    for (size_t k = 0; k < v.size(); ++k) v[k] = x_[rows_[d.base + static_cast<int>(k)]];
    return v;
}

double Engine::residual() const {
    std::vector<double> sums(n_ + 1, 0.0);
    for (int k = 0; k < locals_; ++k) sums[rows_[k]] += amps_[k];
    double worst = 0.0;
    for (int i = 1; i <= nets_; ++i) worst = std::max(worst, std::fabs(sums[i]));
    return worst;
}

// ---- Small signals ------------------------------------------------------------------------------------------
bool Engine::matrixAt(double w) {
    if (tooLarge()) return false;
    load(x_, t_, true);
    std::vector<std::complex<double>> y(g_.size());
    for (size_t s = 0; s < y.size(); ++s) y[s] = {g_[s], w * c_[s]};
    AcLoad l;
    l.w = w;
    l.y = &y;
    for (auto& d : devices_) {
        l.row = rows_.data() + d->base;
        d->ac(l);
    }
    y[0] = 0.0;
    return acLu_.factor(y);
}

bool Engine::response(int device, double w, std::vector<std::complex<double>>& x) {
    const Dust swept;
    x.assign(n_ + 1, 0.0);
    const Device&       d = *devices_[device];
    std::vector<double> rhs(d.pins + d.unknowns(), 0.0);
    if (!d.drive(rhs.data()) || !matrixAt(w)) return false;
    for (size_t k = 0; k < rhs.size(); ++k) x[rows_[d.base + static_cast<int>(k)]] += rhs[k];
    x[0] = 0.0;
    acLu_.solve(x);
    x[0] = 0.0;
    return true;
}

std::complex<double> Engine::response(int device, int terminal, double w, const std::vector<std::complex<double>>& x) {
    if (tooLarge()) return 0.0;
    // This device's part of the equations alone.
    Device&             d = *devices_[device];
    std::vector<double> g(g_.size(), 0.0), c(c_.size(), 0.0), f(d.pins + d.unknowns(), 0.0), q(f);
    Load                l;
    l.x   = x_.data();
    l.row = rows_.data() + d.base;
    l.f   = f.data();
    l.q   = q.data();
    l.g   = g.data();
    l.c   = c.data();
    l.t   = t_;
    l.still = true;
    for (int round = 0; round < 100; ++round) {
        std::fill(g.begin(), g.end(), 0.0);
        std::fill(c.begin(), c.end(), 0.0);
        l.limited = false;
        d.load(l);
        if (!l.limited) break;
    }
    std::vector<std::complex<double>> y(g.size());
    for (size_t s = 0; s < y.size(); ++s) y[s] = {g[s], w * c[s]};
    AcLoad a;
    a.w   = w;
    a.y   = &y;
    a.row = l.row;
    d.ac(a);
    const int            r = rows_[d.base + terminal];
    std::complex<double> sum = 0.0;
    for (int s = 1; r > 0 && s < lu_.slots(); ++s)
        if (lu_.slotRow(s) == r) sum += y[static_cast<size_t>(s)] * x[static_cast<size_t>(lu_.slotCol(s))];
    return sum;
}

bool Engine::noise(int netA, int netB, double w, double& density, std::vector<double>* shares) {
    const Dust swept;
    density = 0.0;
    if (!matrixAt(w)) return false;
    std::vector<std::complex<double>> z(n_ + 1, 0.0);
    z[netA] += 1.0;
    z[netB] -= 1.0;
    acLu_.solveTurned(z);
    z[0] = 0.0;
    if (shares) shares->assign(devices_.size(), 0.0);
    std::vector<Noise> made;
    for (int i = 0; i < count(); ++i) {
        const Device& d = *devices_[i];
        made.clear();
        std::vector<double> x = local(i);
        d.noise(x.data(), made);
        for (const Noise& s : made) {
            const double v2 = std::norm(z[rows_[d.base + s.a]] - (s.b < 0 ? 0.0 : z[rows_[d.base + s.b]])) * s.density;
            density += v2;
            if (shares) (*shares)[i] += v2;
        }
    }
    return true;
}

}  // namespace ckt
