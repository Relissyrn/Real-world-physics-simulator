// =============================================================================
//  circuit/controls.cpp  -  what hands work, and what notices people
// =============================================================================
//  A keypad, a rotary encoder, a joystick, a motion sensor. The first three are
//  nothing but contacts and tracks of carbon. So a program meets here what it meets
//  on a table: contacts that flutter for a millisecond or two, keys that can only be
//  found row by row, pins that nothing pulls up, a stick that never rests exactly in
//  the middle.
//
//  Where the numbers come from: the sheets of a 4x4 membrane keypad (Parallax), of the
//  KY-040 and KY-023 boards (Joy-IT) and of the HC-SR501. How long a contact flutters
//  is what people have measured: none of the sheets says it.
// =============================================================================
#include "kit.hpp"

#include <array>
#include <cstdio>

namespace ckt {

namespace {

constexpr double kSoon = 1e-6;  // s: a hand came between two steps; so soon the next one ends

// A contact as springs and carbon make it: whenever it is worked it opens and closes a few times before it rests.
struct Touch {
    bool     closed = false;   // how it comes to rest
    int      flips  = 0;       // so often it changes until then
    double   next   = kNever;  // s: when it does
    double   span   = 0.0;
    unsigned seed   = 7;       // (the same in every run)

    bool touches() const { return closed != (flips % 2 == 1); }
    // 'bounce': about how long it flutters.
    void go(bool on, double t, double bounce) {
        if (on == closed) return;
        closed = on, span = bounce;
        flips  = bounce > 0.0 ? 2 * (1 + static_cast<int>(wild() * 3.0)) : 0;
        next   = flips > 0 ? t + 0.1 * bounce * (0.3 + wild()) : kNever;
    }
    // True: it has just changed.
    bool moves(double t) {
        if (t < next) return false;
        --flips;
        next = flips > 0 ? next + span * (flips % 2 ? 0.08 : 0.2) * (0.3 + 1.4 * wild()) : kNever;
        return true;
    }

private:
    double wild() { return seed = seed * 1103515245u + 12345u, (seed >> 16 & 0x7fff) / 32768.0; }
};

double powerOf(const View& v, const double* amps, int pins) {
    double w = 0.0;
    for (int k = 0; k < pins; ++k) w += v.v(k) * amps[k];
    return w;
}

std::string written(const char* format, double x) {
    char t[64];
    std::snprintf(t, sizeof t, format, x);
    return t;
}

// ---- Keypad: sixteen contacts between four rows and four columns ------------------------------------------------------------------------
class Keypad : public Device {
    static constexpr int kKeys = 16;

public:
    void set(const Part& p) override {
        ohms_ = p.get("ohms"), bounce_ = p.get("bounce"), narrow_ = p.get("kind") > 0.5, stuck_ = static_cast<int>(std::lround(p.get("held")));
        for (int k = 0; k < kKeys && !begun_; ++k) keys_[static_cast<size_t>(k)].closed = wanted(k);
    }
    void plan(Plan& p) override {
        for (int k = 0; k < kKeys; ++k) at_[static_cast<size_t>(k)] = p.pair(k / 4, 4 + k % 4);
    }
    void load(Load& c) override {
        for (int k = 0; k < kKeys; ++k) c.ohmic(at_[static_cast<size_t>(k)], k / 4, 4 + k % 4, keys_[static_cast<size_t>(k)].touches() ? 1.0 / ohms_ : 1e-12);
    }
    double nextBreak(double t) const override {
        double next = kNever;
        for (int k = 0; k < kKeys; ++k) {
            const Touch& key = keys_[static_cast<size_t>(k)];
            next             = std::min(next, wanted(k) != key.closed ? t + kSoon : key.next);
        }
        return next;
    }
    bool accept(const View& v, const double* amps) override {
        heat_  = powerOf(v, amps, pins);
        begun_ = true;
        bool jumps = false;
        for (int k = 0; k < kKeys; ++k) {
            Touch& key = keys_[static_cast<size_t>(k)];
            if (wanted(k) != key.closed) key.go(wanted(k), v.t1, bounce_), jumps = true;
            else if (key.moves(v.t1)) jumps = true;
        }
        return jumps;
    }
    void hold(int what, double, double) override { finger_ = what; }
    void noise(const double*, std::vector<Noise>& n) const override {
        for (int k = 0; k < kKeys; ++k)
            if (keys_[static_cast<size_t>(k)].touches()) n.push_back({k / 4, 4 + k % 4, 4.0 * kBoltzmann * (ambient + kKelvin) / ohms_});
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override {  // kLevel: which are down, a bit for each
        unsigned down = 0;
        for (int k = 0; k < kKeys; ++k) down |= keys_[static_cast<size_t>(k)].closed ? 1u << k : 0u;
        return s == kLevel ? static_cast<double>(down) : s == kClosed && down ? 1.0 : 0.0;
    }
    std::string words() const override {
        std::string names;
        int         many = 0;
        for (int k = 0; k < kKeys; ++k)
            if (keys_[static_cast<size_t>(k)].closed) names += (many++ ? " and " : "") + std::string(1, "123A456B789C*0#D"[k]);
        return many == 0 ? std::string() : names + (many == 1 ? " is down" : " are down");
    }
    void inherit(const Device& d) override {
        const Keypad& o = static_cast<const Keypad&>(d);
        keys_ = o.keys_, finger_ = o.finger_, begun_ = o.begun_;
        for (int k = 0; k < kKeys && !begun_; ++k) keys_[static_cast<size_t>(k)].closed = wanted(k);
    }

private:
    bool wanted(int k) const { return (k + 1 == finger_ || k + 1 == stuck_) && !(narrow_ && k % 4 == 3); }
    std::array<Quad, kKeys>  at_;
    std::array<Touch, kKeys> keys_;
    double ohms_ = 100.0, bounce_ = 2e-3, heat_ = 0.0;
    int    finger_ = 0, stuck_ = 0;
    bool   narrow_ = false, begun_ = false;
};

// ---- Rotary encoder: two contacts that close one after the other -----------------------------------------------------------------------------
// From one click to the next, clockwise: CLK closes, DT closes, CLK opens, DT opens. Which of them comes first tells the way.
class Encoder : public Device {
    enum { Clk, Dt, Sw, Plus, Gnd };

public:
    void set(const Part& p) override {
        bounce_ = p.get("bounce"), pull_ = p.get("pull"), press_ = p.pressed;
        goal_ = 4 * std::lround(p.get("turned"));
        if (!begun_) stand();
    }
    void plan(Plan& p) override {
        for (int k = 0; k < 3; ++k) down_[k] = p.pair(k, Gnd);
        for (int k = 0; k < 2; ++k) up_[k] = p.pair(Plus, k);
    }
    void load(Load& c) override {
        for (int k = 0; k < 3; ++k) c.ohmic(down_[k], k, Gnd, touch_[k].touches() ? 2.0 : 1e-12);
        for (int k = 0; k < 2; ++k) c.ohmic(up_[k], Plus, k, pull_ > 0.0 ? 1.0 / pull_ : 1e-12);
    }
    double nextBreak(double t) const override {
        double next = press_ != touch_[Sw].closed ? t + kSoon : kNever;
        if (at_ != goal_) next = std::min(next, std::max(due_, t + kSoon));
        for (const Touch& k : touch_) next = std::min(next, k.next);
        return next;
    }
    bool accept(const View& v, const double* amps) override {
        const double t = v.t1;
        heat_  = powerOf(v, amps, pins);
        begun_ = true;
        bool jumps = false;
        for (Touch& k : touch_) jumps = k.moves(t) || jumps;
        if (press_ != touch_[Sw].closed) touch_[Sw].go(press_, t, 3.0 * bounce_), jumps = true;
        if (at_ != goal_ && t >= due_) {  // a quarter of a click further, the quicker the more of them are to come
            const double pace = std::clamp(0.05 / static_cast<double>(std::labs(goal_ - at_)), 2.5e-3, 1.25e-2);
            at_ += goal_ > at_ ? 1 : -1;
            for (int k = 0; k < 2; ++k) touch_[k].go(closes(k), t, std::min(bounce_, 0.3 * pace));
            due_ = t + pace, jumps = true;
        }
        return jumps;
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kAngle ? 2.0 * kPi * static_cast<double>(at_) / 80.0 : s == kClosed && touch_[Sw].closed ? 1.0 : 0.0; }
    std::string words() const override {
        const long clicks = at_ / 4;
        return clicks == 0 ? "where it began" : std::to_string(std::labs(clicks)) + (std::labs(clicks) == 1 ? " click " : " clicks ") + (clicks > 0 ? "to the right" : "to the left");
    }
    void inherit(const Device& d) override {
        const Encoder& o = static_cast<const Encoder&>(d);
        at_ = o.at_, due_ = o.due_, begun_ = o.begun_;
        for (int k = 0; k < 3; ++k) touch_[k] = o.touch_[k];
        if (!begun_) stand();
    }

private:
    bool closes(int k) const {
        const long q = ((at_ % 4) + 4) % 4;
        return k == Clk ? q == 1 || q == 2 : q == 2 || q == 3;
    }
    void stand() {  // before anything has happened
        at_ = goal_, touch_[Sw].closed = press_;
        for (int k = 0; k < 2; ++k) touch_[k].closed = closes(k);
    }
    Quad   down_[3], up_[2];
    Touch  touch_[3];
    double bounce_ = 5e-4, pull_ = 1e4, due_ = 0.0, heat_ = 0.0;
    long   at_ = 0, goal_ = 0;  // in quarters of a click
    bool   press_ = false, begun_ = false;
};

// ---- Joystick: two potentiometers under a stick, and a push button -----------------------------------------------------------------------------
class Joystick : public Device {
    enum { Gnd, Plus, X, Y, Sw };

public:
    void set(const Part& p) override {
        ohms_ = p.get("ohms"), bounce_ = p.get("bounce"), press_ = p.pressed;
        rest_[0] = p.get("x") / 100.0, rest_[1] = p.get("y") / 100.0;
        const double off = p.get("centre") / 100.0;
        off_[0] = off, off_[1] = -0.6 * off;
        if (!begun_) stand();
    }
    void plan(Plan& p) override {
        for (int k = 0; k < 2; ++k) up_[k] = p.pair(Plus, X + k), down_[k] = p.pair(X + k, Gnd);
        sw_ = p.pair(Sw, Gnd);
    }
    void load(Load& c) override {
        for (int k = 0; k < 2; ++k) c.ohmic(up_[k], Plus, X + k, 1.0 / track(1.0 - share(X + k))), c.ohmic(down_[k], X + k, Gnd, 1.0 / track(share(X + k)));
        c.ohmic(sw_, Sw, Gnd, touch_.touches() ? 2.0 : 1e-12);
    }
    double nextBreak(double t) const override {
        double next = press_ != touch_.closed ? t + kSoon : touch_.next;
        if (goal(0) != at_[0] || goal(1) != at_[1]) next = std::min(next, std::max(due_, t + kSoon));
        return next;
    }
    bool accept(const View& v, const double* amps) override {
        const double t = v.t1;
        heat_  = powerOf(v, amps, pins);
        begun_ = true;
        bool jumps = touch_.moves(t);
        if (press_ != touch_.closed) touch_.go(press_, t, bounce_), jumps = true;
        if ((goal(0) != at_[0] || goal(1) != at_[1]) && t >= due_) {  // the stick is there within some hundredths of a second
            for (int k = 0; k < 2; ++k) {
                const double way = goal(k) - at_[k];
                at_[k]           = std::fabs(way) < 2e-3 ? goal(k) : at_[k] + 0.12 * way;
            }
            due_ = t + 1e-3, jumps = true;
        }
        return jumps;
    }
    void hold(int what, double x, double y) override {
        held_          = what != 0;
        const double r = std::max(1.0, std::hypot(x, y));
        hand_[0] = x / r, hand_[1] = y / r;
    }
    void noise(const double*, std::vector<Noise>& n) const override {
        const double kt = 4.0 * kBoltzmann * (ambient + kKelvin);
        for (int k = X; k <= Y; ++k) n.push_back({Plus, k, kt / track(1.0 - share(k))}), n.push_back({k, Gnd, kt / track(share(k))});
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kAngle ? at_[0] : s == kAngle2 ? at_[1] : s == kClosed && touch_.closed ? 1.0 : 0.0; }
    double share(int pin) const override { return pin == X || pin == Y ? std::clamp(0.5 + 0.5 * (at_[pin - X] + off_[pin - X]), 0.0, 1.0) : 0.0; }
    void   inherit(const Device& d) override {
        const Joystick& o = static_cast<const Joystick&>(d);
        for (int k = 0; k < 2; ++k) at_[k] = o.at_[k], hand_[k] = o.hand_[k];
        touch_ = o.touch_, due_ = o.due_, held_ = o.held_, begun_ = o.begun_;
        if (!begun_) stand();
    }

private:
    double goal(int k) const { return held_ ? hand_[k] : rest_[k]; }
    double track(double piece) const { return std::max(0.5, ohms_ * piece); }  // (the wiper touches with half an ohm)
    void   stand() { at_[0] = goal(0), at_[1] = goal(1), touch_.closed = press_; }
    Quad   up_[2], down_[2], sw_;
    Touch  touch_;
    double ohms_ = 1e4, bounce_ = 2e-3, due_ = 0.0, heat_ = 0.0;
    double at_[2] = {}, rest_[2] = {}, hand_[2] = {}, off_[2] = {};  // -1 to 1: to the right, up
    bool   held_ = false, press_ = false, begun_ = false;
};

// ---- HC-SR501: warmth that moves -------------------------------------------------------------------------------------------------------------------
// Its lens throws the picture of a warm body now on one, now on the other half of a crystal: it sees only what moves.
class Pir : public Kit {
    static constexpr double kBlind = 2.5;  // s: so long it sees nothing after each pulse

public:
    explicit Pir(const Part& p) : Kit(p, 4.5, 20.0, 3.3) { out(p, "OUT", 1000.0); }
    void set(const Part& p) override { delay_ = p.get("delay"), warm_ = p.get("warm"), again_ = p.get("jumper") > 0.5, walks_ = p.get("moves") > 0.5 || p.pressed; }
    void hold(int what, double, double) override { hand_ = what != 0; }
    bool talks() const override { return false; }
    double seen(Seen s) const override { return s == kClosed ? (moves() ? 1.0 : 0.0) : s == kGlow ? (awake_ && high_ ? 1.0 : 0.0) : Kit::seen(s); }
    std::string words() const override {
        if (!awake_) return {};
        if (now_ < ready_) return written("gets used to the room: %.0f s", std::ceil(ready_ - now_));
        if (high_) return written("somebody was there: high for %.1f s", std::max(0.0, until_ - now_));
        return now_ < blind_ ? written("sees nothing for %.1f s", blind_ - now_) : "all is quiet";
    }
    void inherit(const Device& d) override {
        Kit::inherit(d);
        const Pir& o = static_cast<const Pir&>(d);
        now_ = o.now_, ready_ = o.ready_, until_ = o.until_, blind_ = o.blind_, high_ = o.high_, hand_ = o.hand_;
    }

protected:
    void wakes(double t, bool on) override {
        now_ = t, ready_ = t + warm_, blind_ = 0.0, high_ = false;
        put(0, on ? Low : Open);
    }
    double draws() const override { return 6.5e-5; }
    double due() const override { return now_ < ready_ ? ready_ : high_ ? until_ : now_ < blind_ ? blind_ : kNever; }
    void   lives(const View& v) override {
        now_ = v.t1;
        if (now_ < ready_) return;
        if (high_) {
            if (again_ && moves()) until_ = now_ + delay_;
            if (now_ >= until_) high_ = false, blind_ = now_ + kBlind, put(0, Low);
        } else if (moves() && now_ >= blind_) {
            high_ = true, until_ = now_ + delay_, put(0, High);
        }
    }

private:
    bool   moves() const { return walks_ || hand_; }
    double delay_ = 3.0, warm_ = 2.0, now_ = 0.0, ready_ = 0.0, until_ = 0.0, blind_ = 0.0;
    bool   again_ = true, walks_ = false, hand_ = false, high_ = false;
};

template <class D>
std::unique_ptr<Device> make(const Part& p) {
    std::unique_ptr<Device> d = std::make_unique<D>();
    d->set(p);
    return d;
}

}  // namespace

std::unique_ptr<Device> makeControl(const Part& p) {
    switch (p.is) {
        case Is::Keypad: return make<Keypad>(p);
        case Is::Encoder: return make<Encoder>(p);
        case Is::Joystick: return make<Joystick>(p);
        case Is::Pir: return std::make_unique<Pir>(p);
        case Is::Remote: case Is::Infrared: return makeRemote(p);
        default: return makeStepper(p);
    }
}

}  // namespace ckt
