// =============================================================================
//  circuit_tests_infrared.hpp  -  checks of remote controls and their receivers:
//                                 the languages, the light, the libraries, and
//                                 what people do wrong
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. How long the flashes of each
//  language last is compared with what its makers have published, the codes of the
//  keys with the tables that everybody copies from each other, and the receiver with
//  the data sheet of Vishay's TSOP382 (document 81733).
// =============================================================================
#pragma once

#include "circuit/infrared.hpp"

namespace {

// ---- The languages -------------------------------------------------------------------------------------------------------------------------
// What a receiver that looks every 50 us makes of flashes (us of light, darkness, light ...): the pause before them first. Its
// output holds each flash for 'longer' us more than it lasted, and the first look comes 'first' us after the light.
std::vector<int> rayTicks(const std::vector<double>& us, double gap, double longer, double first) {
    std::vector<int>    t{static_cast<int>(gap / 50.0)};
    std::vector<double> edges;
    double              x = 0.0;
    for (size_t k = 0; k < us.size(); ++k) edges.push_back(x + (k % 2 == 0 ? 0.0 : longer)), x += us[k];
    edges.push_back(x + longer);
    for (size_t k = 0; k + 1 < edges.size(); ++k) t.push_back(static_cast<int>(std::floor((edges[k + 1] + first) / 50.0) - std::floor((edges[k] + first) / 50.0)));
    return t;
}

void testRayLanguages() {
    using ckt::Flash;
    using ckt::Tongue;
    std::string  bad;
    std::mt19937 dice(2027);
    auto         some = [&](int below) { return static_cast<int>(dice() % static_cast<unsigned>(below)); };
    // There and back, with what a receiver and a clock of 50 us do to the lengths.
    int sent = 0, wrong = 0;
    for (int k = 1; k < static_cast<int>(Tongue::kCount); ++k) {
        const Tongue g = static_cast<Tongue>(k);
        if (g == Tongue::Width || g == Tongue::Distance) continue;  // (names for what is in no language)
        for (int i = 0; i < 400; ++i) {
            Flash f;
            f.tongue = g;
            switch (g) {
                case Tongue::Denon:
                case Tongue::Sharp: f.address = some(32), f.command = some(256); break;
                case Tongue::Rc5: f.address = some(32), f.command = some(128), f.flags = some(2) ? Flash::Toggle : 0; break;
                case Tongue::Rc6: f.address = some(256), f.command = some(256), f.flags = some(2) ? Flash::Toggle : 0; break;
                case Tongue::Rc6a: f.address = some(256), f.command = some(256), f.extra = some(0x4000), f.flags = some(2) ? Flash::Toggle : 0; break;
                case Tongue::Sony: f.bits = i % 3 == 0 ? 12 : i % 3 == 1 ? 15 : 20, f.address = some(i % 3 == 0 ? 32 : i % 3 == 1 ? 256 : 8192), f.command = some(128); break;
                case Tongue::Jvc: f.address = some(256), f.command = some(256); break;
                case Tongue::Lg:
                case Tongue::Lg2: f.address = some(256), f.command = some(65536); break;
                case Tongue::Kaseikyo: f.extra = some(65536) | 1, f.address = some(4096), f.command = some(256); break;
                case Tongue::Panasonic:
                case Tongue::KaseikyoDenon:
                case Tongue::KaseikyoJvc:
                case Tongue::KaseikyoMitsubishi:
                case Tongue::KaseikyoSharp: f.address = some(4096), f.command = some(256); break;
                case Tongue::Onkyo: f.address = some(65536), f.command = some(65536); break;
                case Tongue::Apple: f.address = 0x87ee, f.command = some(256), f.extra = some(256); break;
                case Tongue::Samsung48: f.address = some(65536), f.command = some(65536); break;
                case Tongue::SamsungLg: f.address = some(65536), f.command = some(256); break;
                default: f.address = i % 2 ? some(256) : 256 + some(60000), f.command = some(256);
            }
            Tongue    want = g;
            int       address = f.address;
            long long command = f.command;
            // Some say the same with other names: what tells them apart is how they go on while the key stays down, or nothing.
            if (g == Tongue::Nec2) want = Tongue::Nec;
            if (g == Tongue::SamsungLg) want = Tongue::Samsung;
            if (g == Tongue::SamsungLg && (address & 255) == (address >> 8)) address &= 255;
            if (g == Tongue::Onkyo && (address == 0x87ee || ((command ^ command >> 8) & 255) == 255)) continue;
            if ((g == Tongue::Nec || g == Tongue::Nec2) && address > 255 && (((address ^ address >> 8) & 255) == 255 || address == 0x87ee)) continue;
            if (g == Tongue::Samsung && address > 255 && (address & 255) == (address >> 8)) continue;
            Flash got;
            ++sent;
            const bool ok = ckt::understood(rayTicks(ckt::flashesOf(f), 4e5, some(80) - 20.0, some(50)), Flash(), got);
            if (ok && got.tongue == want && got.address == address && got.command == command && (!f.extra || got.extra == f.extra) && !(got.flags & (Flash::Wrong | Flash::Again)) && !((got.flags ^ f.flags) & Flash::Toggle)) continue;
            if (++wrong <= 3) bad += say(" %s, address %x, command %llx: understood as %s, %x, %llx;", ckt::tongueName(g), f.address, f.command, ok ? ckt::tongueName(got.tongue) : "nothing", got.address, got.command);
        }
    }
    // A key that stays down. Some have a short form for that, which means the last key; the others say it all once more, soon.
    int again = 0;
    for (Tongue g : {Tongue::Nec, Tongue::Onkyo, Tongue::Apple, Tongue::Lg, Tongue::Lg2, Tongue::Jvc, Tongue::Samsung, Tongue::Sony, Tongue::Panasonic, Tongue::Rc5, Tongue::Rc6}) {
        const bool brief = g != Tongue::Samsung && g != Tongue::Sony && g != Tongue::Panasonic && g != Tongue::Rc5 && g != Tongue::Rc6;
        Flash      f, first, got;
        // (Sony: the library takes a pause of 24 ms at most for that, which only messages with many ones leave in their 45 ms.)
        f.tongue = g, f.address = g == Tongue::Apple ? 0x87ee : g == Tongue::Sony ? 0x1d : 0x12, f.command = g == Tongue::Onkyo ? 0x1234 : g == Tongue::Sony ? 0x6f : 0x34, f.bits = g == Tongue::Sony ? 12 : 0;
        const std::vector<double> whole = ckt::flashesOf(f), next = ckt::flashesOf(f, true);
        double                    length = 0.0;
        for (double x : whole) length += x;
        const bool one = ckt::understood(rayTicks(whole, 4e5, 30.0, 7.0), Flash(), first);
        const bool two = ckt::understood(rayTicks(next, 1e3 * ckt::tonguePeriod(g) - length, 30.0, 7.0), first, got);
        if (one && two && (next.size() < whole.size()) == brief && (got.flags & Flash::Again) && got.command == f.command && got.address == first.address) ++again;
        else bad += say(" %s does not go on as a key that stays down (%d %d, %d flashes after %d, flags %x);", ckt::tongueName(g), one, two, static_cast<int>(next.size()), static_cast<int>(whole.size()), got.flags);
    }
    // What their makers say about them: the head, a one, a zero (us), how many flashes a message has, and how quickly the light flickers (kHz).
    // 'address' and 'command' are such that the first two bits sent are a one and a zero, or with 'turned' a zero and a one.
    struct Known {
        Tongue tongue;
        int    bits, address, command;
        bool   turned;
        double mark, space, one[2], zero[2];
        int    flashes;
        double kilohertz;
    };
    const Known known[] = {
        {Tongue::Nec, 0, 0x01, 0x02, false, 9000, 4500, {562.5, 1687.5}, {562.5, 562.5}, 34, 38},   // NEC, and everybody after them: the address first, its lowest bit first
        {Tongue::Samsung, 0, 0x01, 0x02, false, 4500, 4500, {560, 1690}, {560, 560}, 34, 38},
        {Tongue::Sony, 12, 0x01, 0x01, false, 2400, 600, {1200, 600}, {600, 600}, 13, 40},          // SIRC: the flashes differ, not the pauses; the command first
        {Tongue::Jvc, 0, 0x01, 0x02, false, 8400, 4200, {526, 1578}, {526, 526}, 18, 38},
        {Tongue::Panasonic, 0, 0x01, 0x02, true, 3456, 1728, {432, 1296}, {432, 432}, 50, 37},      // Kaseikyo, 48 bits: the maker first, Panasonic is 0x2002
        {Tongue::Lg, 0, 0x80, 0x02, false, 9000, 4200, {500, 1580}, {500, 550}, 30, 38},            // the highest bit first
        {Tongue::Denon, 0, 0x01, 0x02, false, 0, 0, {260, 1820}, {260, 780}, 16, 38},               // no head at all
    };
    int fits = 0;
    for (const Known& q : known) {
        Flash f;
        f.tongue = q.tongue, f.bits = q.bits, f.address = q.address, f.command = q.command;
        const std::vector<double> us = ckt::flashesOf(f);
        const size_t              at = q.mark > 0.0 ? 2 : 0, one = at + (q.turned ? 2 : 0), zero = at + (q.turned ? 0 : 2);
        std::string               why;
        auto                      near = [&](const char* what, size_t k, double want) {
            if (k >= us.size() || std::fabs(us[k] - want) > 0.1 * want + 1.0) why += say(" %s %.0f instead of %.0f us", what, k < us.size() ? us[k] : 0.0, want);
        };
        if (q.mark > 0.0) near("head", 0, q.mark), near("pause after it", 1, q.space);
        near("flash of a one", one, q.one[0]), near("pause of a one", one + 1, q.one[1]), near("flash of a zero", zero, q.zero[0]), near("pause of a zero", zero + 1, q.zero[1]);
        if (static_cast<int>(us.size() + 1) / 2 != q.flashes) why += say(" %d flashes instead of %d", static_cast<int>(us.size() + 1) / 2, q.flashes);
        if (ckt::tongueKilohertz(q.tongue) != q.kilohertz) why += say(" %.0f kHz", ckt::tongueKilohertz(q.tongue));
        if (why.empty()) ++fits;
        else bad += std::string(" ") + ckt::tongueName(q.tongue) + ":" + why + ";";
    }
    {
        // Philips: every bit lasts as long, and the light comes or goes in its middle. RC5 has 14 bits of 1.778 ms, RC6 a head
        // of 2.666 ms and bits of 0.889 ms, with one that is twice as long.
        Flash f;
        f.tongue = Tongue::Rc5, f.address = 5, f.command = 0x35;
        double all = 0.0, least = 1e9;
        for (double x : ckt::flashesOf(f)) all += x, least = std::min(least, x);
        if (std::fabs(least - 889.0) > 5.0 || all < 13.0 * 1778.0 - 900.0 || all > 14.0 * 1778.0) bad += say(" RC5: its shortest flash %.0f us, all of it %.0f us;", least, all);
        else ++fits;
        f.tongue = Tongue::Rc6, f.address = 1, f.command = 0x42;
        const std::vector<double> us = ckt::flashesOf(f);
        all = 0.0;
        for (double x : us) all += x;
        // (head 6 + 2 units, start bit 2, three bits of its kind 6, the long one 4, 16 bits 32: 52 units, less the darkness that its end may be)
        if (us.size() < 4 || std::fabs(us[0] - 2666.0) > 30.0 || std::fabs(us[1] - 889.0) > 10.0 || all < 50.5 * 444.4 || all > 52.5 * 444.4) bad += say(" RC6: head %.0f and %.0f us, all of it %.0f us;", us.empty() ? 0.0 : us[0], us.size() < 2 ? 0.0 : us[1], all);
        else ++fits;
    }
    // The keys of the remote controls that are sold with Arduino kits, as every guide lists them: what the old library printed for each.
    struct Code {
        const char*   label;
        std::uint64_t value;
    };
    const Code car[] = {{"CH-", 0xFFA25D}, {"CH", 0xFF629D}, {"CH+", 0xFFE21D}, {"|<<", 0xFF22DD}, {">>|", 0xFF02FD}, {">||", 0xFFC23D}, {"-", 0xFFE01F}, {"+", 0xFFA857}, {"EQ", 0xFF906F}, {"0", 0xFF6897}, {"100+", 0xFF9867},
                        {"200+", 0xFFB04F}, {"1", 0xFF30CF}, {"2", 0xFF18E7}, {"3", 0xFF7A85}, {"4", 0xFF10EF}, {"5", 0xFF38C7}, {"6", 0xFF5AA5}, {"7", 0xFF42BD}, {"8", 0xFF4AB5}, {"9", 0xFF52AD}};
    const Code pad[] = {{"1", 0xFFA25D}, {"2", 0xFF629D}, {"3", 0xFFE21D}, {"4", 0xFF22DD}, {"5", 0xFF02FD}, {"6", 0xFFC23D}, {"7", 0xFFE01F}, {"8", 0xFFA857}, {"9", 0xFF906F}, {"*", 0xFF6897}, {"0", 0xFF9867}, {"#", 0xFFB04F},
                        {"up", 0xFF18E7}, {"left", 0xFF10EF}, {"OK", 0xFF38C7}, {"right", 0xFF5AA5}, {"down", 0xFF4AB5}};
    const Code tv[] = {{"ON", 0xE0E040BF}, {"MUTE", 0xE0E0F00F}, {"1", 0xE0E020DF}, {"2", 0xE0E0A05F}, {"3", 0xE0E0609F}, {"VOL+", 0xE0E0E01F}, {"VOL-", 0xE0E0D02F}, {"CH+", 0xE0E048B7}, {"CH-", 0xE0E008F7}};   // Samsung
    const Code sony[] = {{"ON", 0xA90}, {"MUTE", 0x290}, {"1", 0x010}, {"2", 0x810}, {"3", 0x410}, {"VOL+", 0x490}, {"VOL-", 0xC90}, {"CH+", 0x090}, {"CH-", 0x890}};
    int        keys = 0;
    auto       listed = [&](int which, const Code* codes, size_t count, bool all) {
        const ckt::RemoteKind& r = ckt::remoteKind(which);
        if (all && r.keys.size() != count) bad += say(" %s has %d keys;", r.name, static_cast<int>(r.keys.size()));
        for (size_t k = 0; k < count; ++k) {
            const auto q = std::find_if(r.keys.begin(), r.keys.end(), [&](const ckt::RemoteKey& key) { return std::string(key.label) == codes[k].label; });
            Flash      f, got;
            if (q != r.keys.end()) f.tongue = r.tongue, f.address = r.address, f.command = q->command, ckt::understood(rayTicks(ckt::flashesOf(f), 1e6, 20.0, 0.0), Flash(), got);
            if (q != r.keys.end() && got.asBefore() == codes[k].value) ++keys;
            else bad += say(" %s, key %s: %llX instead of %llX;", r.name, codes[k].label, static_cast<unsigned long long>(got.asBefore()), static_cast<unsigned long long>(codes[k].value));
        }
    };
    listed(0, car, sizeof car / sizeof car[0], true), listed(1, pad, sizeof pad / sizeof pad[0], true), listed(2, tv, sizeof tv / sizeof tv[0], false), listed(3, sony, sizeof sony / sizeof sony[0], false);
    result(bad.empty() && wrong == 0, "Remote controls: what they say is understood, in every language",
           say("%d messages in %d languages there and back, %d wrong; %d go on while a key stays down; %d have the lengths that their makers give; %d keys have the codes that the guides list%s", sent,
               static_cast<int>(Tongue::kCount) - 3, wrong, again, fits, keys, bad.c_str()));
}

// ---- The receiver, against its data sheet ---------------------------------------------------------------------------------------------------
// A receiver at a supply, with a remote control or a lamp before it. Every change of its output is noted.
// What the review says of a circuit, without the note that a sheet without probes always gets.
std::string rayHints(const Live& l) {
    std::string all;
    for (const Finding& f : review(l))
        if (f.text != "Nothing is on the scope.") all += f.text + " ";
    return all;
}

struct RayTrial {
    Draft               d{"", ""};
    Sheet               s;
    Live                l;
    std::vector<double> edges;  // s: when it began to hear light, ceased, began ...
    int                 ir = -1, rc = -1;
    std::string         bad;

    explicit RayTrial(double volts = 5.0, double metres = 2.0) {
        d.put(Is::Supply, "V1", -10, 5, 0, {{"volts", volts}});
        d.put(Is::Infrared, "IR1", 10, 0, 0, {{"metres", metres}, {"lux", 0.0}});
        d.ground(-10, 10), d.ground(4, 4);
        d.wire("V1.+ -10,2 IR1.VCC"), d.wire("V1.- -10,10"), d.wire("IR1.GND 4,0 4,4");
    }
    RayTrial& remote(int kind, double metres = 2.0) {
        d.put(Is::Remote, "RC1", 30, 0, 0, {{"kind", static_cast<double>(kind)}, {"metres", metres}});
        return *this;
    }
    // An LED before it, on a generator of square waves: 'share' per cent of the time it is lit.
    RayTrial& lamp(double hertz, double share = 33.3, double ohms = 100.0) {
        d.put(Is::Generator, "G1", 30, 25, 0, {{"hertz", hertz}, {"duty", share}, {"ohms", 1.0}}), d.put(Is::Resistor, "R1", 36, 20, 0, {{"ohms", ohms}});
        d.put(Is::Led, "D1", 44, 23, 1, {{"colour", 6.0}, {"volts", 1.2}, {"amps", 0.05}, {"rs", 1.5}});
        d.wire("G1.+ 30,20 R1.1"), d.wire("R1.2 44,20 D1.A"), d.wire("G1.- 30,30"), d.wire("D1.K 44,30"), d.ground(30, 30), d.ground(44, 30);
        return *this;
    }
    RayTrial& set(const char* part, const char* key, double v) {
        partOf(d.sheet, part).put(key, v);
        return *this;
    }
    // Two pins become one net, by a name at each of them.
    RayTrial& tie(const char* a, const char* b, const char* name) {
        for (const char* pin : {a, b}) {
            Spot at;
            if (d.sheet.pinAt(pin, at)) d.label(name, at.x, at.y);
            else d.trouble += std::string(" there is no pin ") + pin;
        }
        return *this;
    }
    bool begin(double window = 0.5) {
        if (!d.trouble.empty()) bad += " drawn wrongly:" + d.trouble + ";";
        s = d.done(), s.setOption("window", window);
        l.window(window), l.update(s);
        ir = placeOf(s, "IR1"), rc = s.named("RC1");
        return bad.empty();
    }
    void hold(int key) { l.hold(s.parts[static_cast<size_t>(rc)].id, key, 0.0, 0.0); }
    void go(double seconds) {
        const double end = l.time() + seconds;
        bool         low = l.device(ir)->seen(ckt::kClosed) > 0.5;
        while (l.time() < end - 1e-12) {
            if (!l.engine() || !const_cast<ckt::Engine*>(l.engine())->step(end)) {
                bad += " it stands still: " + l.error() + ";";
                return;
            }
            const bool now = l.device(ir)->seen(ckt::kClosed) > 0.5;
            if (now != low) edges.push_back(l.time()), low = now;
        }
    }
    // How many changes the first message has: it ends with a pause of 8 ms.
    size_t first() const {
        size_t k = 2;
        while (k < edges.size() && edges[k] - edges[k - 1] < 8e-3) k += 2;
        return std::min(k, edges.size());
    }
    // What was said with the first message, as a program that looks every 50 us would take it.
    bool heard(ckt::Flash& f) const {
        if (edges.size() < 2) return false;
        std::vector<int> t{100000};
        for (size_t k = 1; k < first(); ++k) t.push_back(static_cast<int>(std::lround((edges[k] - edges[k - 1]) / 5e-5)));
        return ckt::understood(t, ckt::Flash(), f);
    }
    std::string words() const { return l.device(ir)->words(); }
    double      out() const { return l.volts(ir, s.parts[static_cast<size_t>(ir)].kind().pin("OUT")); }
};

// From how far away is a key of this remote control still understood?
double rayReach(int kind, int carrier, double lux, std::string& bad) {
    double near = 0.1, far = 60.0;
    for (int k = 0; k < 12; ++k) {
        const double m = std::sqrt(near * far);
        RayTrial     t(5.0, m);
        t.remote(kind, m).set("IR1", "carrier", carrier).set("IR1", "lux", lux);
        if (!t.begin()) break;
        t.go(0.02), t.hold(5), t.go(0.03), t.hold(0), t.go(0.09);
        ckt::Flash f;
        (t.heard(f) && f.tongue == ckt::remoteKind(kind).tongue && f.command == ckt::remoteKind(kind).keys[4].command ? near : far) = m;
        bad += t.bad;
    }
    return near;
}

void testRayReceiver() {
    using ckt::Flash;
    std::string  bad, told;
    const double period = 1e6 / 38e3;  // us
    // Every remote control at two metres: what it says arrives, its flashes begin and end as late as the data sheet allows.
    int    kinds = 0;
    double soonest = 1e9, latest = 0.0, shortest = 1e9, longest = -1e9;
    for (int kind = 0; kind < ckt::kRemoteKinds; ++kind) {
        RayTrial t;
        t.remote(kind).set("IR1", "carrier", kind >= 4 ? 2.0 : kind == 3 ? 4.0 : 3.0);  // (36 kHz for Philips, 40 kHz for Sony, 38 kHz else)
        if (!t.begin()) { bad += t.bad; continue; }
        t.go(0.02), t.hold(5);
        const double from = t.l.time();
        t.go(0.03), t.hold(0), t.go(0.15);
        const ckt::RemoteKind& r = ckt::remoteKind(kind);
        Flash                  want, got;
        want.tongue = r.tongue, want.address = r.address, want.command = r.keys[4].command;
        const std::vector<double> us = ckt::flashesOf(want);
        const double              cycle = 1e3 / ckt::tongueKilohertz(r.tongue);
        if (t.edges.size() < (kind < 4 ? us.size() + 1 : 20)) { bad += say(" %s: only %d changes of its output;", r.name, static_cast<int>(t.edges.size())); continue; }
        const double delay = 1e6 * (t.edges[0] - from) / cycle;
        soonest = std::min(soonest, delay), latest = std::max(latest, delay);
        // (Philips: which halves are light depends on a bit that changes with every press, so the lengths are not compared there.)
        for (size_t k = 0; k < us.size() && kind < 4; k += 2) {
            const double more = (1e6 * (t.edges[k + 1] - t.edges[k]) - us[k]) / cycle;
            shortest = std::min(shortest, more), longest = std::max(longest, more);
        }
        if (t.heard(got) && got.tongue == r.tongue && got.address == r.address && got.command == r.keys[4].command) ++kinds;
        else bad += say(" %s: understood as %s, address %x, command %llx;", r.name, ckt::tongueName(got.tongue), got.address, got.command);
        if (t.words().find(std::string("heard ") + ckt::tongueName(r.tongue)) != 0) bad += std::string(" ") + r.name + ": it says '" + t.words() + "';";
        bad += t.bad;
    }
    // (t_d: 7 to 15 periods; t_po: the flash less 5 periods to the flash and 6 more.)
    if (soonest < 7.0 || latest > 15.0) bad += say(" it answers after %.1f to %.1f periods;", soonest, latest);
    if (shortest < -5.0 || longest > 6.0) bad += say(" its flashes are %.1f to %.1f periods longer than the light;", shortest, longest);
    (void)period;
    // How far it reaches: 0.15 mW/m2 are enough in the dark, and the remote control gives 20 mW/sr, a third of the time. What its
    // filter takes of that is 0.55 of the peak; the sheet's figure is for light that is on half of the time, of which it takes 2/pi.
    const double dark = rayReach(0, 3, 0.0, bad), most = std::sqrt(20e-3 * 0.5513 / (0.15e-3 * 2.0 / ckt::kPi));
    if (dark > most || dark < 0.9 * most) bad += say(" in the dark it reaches %.2f m, and %.2f m is where the light gets too weak;", dark, most);
    // Daylight: with 10 W/m2 of it (8,200 lx of the sun) the sheet's figure 6 asks for 0.92 mW/m2, six times as much.
    const double room = rayReach(0, 3, 300.0, bad), day = rayReach(0, 3, 8200.0, bad), sun = rayReach(0, 3, 50000.0, bad);
    if (!(room < dark && day < room && sun < day) || std::fabs(day / dark - std::sqrt(0.15 / 0.92)) > 0.03) bad += say(" it reaches %.2f m in a room, %.2f m by day, %.2f m in the sun;", room, day, sun);
    // Its filter is a tenth of its frequency wide: light of 38 kHz at receivers for the other frequencies.
    static constexpr double kHertz[] = {30e3, 33e3, 36e3, 38e3, 40e3, 56e3};
    std::string             reaches;
    for (int c = 0; c < 6; ++c) {
        const double m = c == 3 ? dark : rayReach(0, c, 0.0, bad), x = 38e3 / kHertz[c], by = 10.0 * (x - 1.0 / x), theory = dark / std::pow(1.0 + by * by, 0.25);
        reaches += say("%s%.1f", c ? ", " : "", m);
        if (std::fabs(m / theory - 1.0) > 0.12) bad += say(" a receiver for %.0f kHz reaches %.2f m instead of %.2f m;", 1e-3 * kHertz[c], m, theory);
    }
    // Its supply: 0.27 to 0.45 mA; its output: lifted by 30 kOhm, and no more than 0.1 V when it takes 0.5 mA.
    double idle = 0.0, high = 0.0, low = 1.0;
    {
        RayTrial t(3.3);
        t.remote(0);
        t.d.put(Is::Resistor, "R9", 10, -12, 0, {{"ohms", 6400.0}}), t.tie("R9.1", "IR1.OUT", "out").tie("R9.2", "IR1.VCC", "supply");
        if (t.begin()) {
            t.go(0.02), idle = std::fabs(t.l.through(placeOf(t.s, "V1"))), high = t.out();
            t.hold(1), t.go(0.004), low = t.out(), t.hold(0);  // (in the long flash at the head)
        }
        bad += t.bad;
        if (idle < 0.27e-3 || idle > 0.45e-3) bad += say(" it takes %.3f mA;", 1e3 * idle);
        if (std::fabs(high - 3.3) > 0.01 || low > 0.1 || low < 0.0) bad += say(" its output is at %.3f V, and at %.3f V while it hears light;", high, low);
    }
    {
        // Alone, its output is 30 kOhm away from its supply.
        RayTrial t(5.0);
        t.d.put(Is::Resistor, "R9", 10, 12, 0, {{"ohms", 30000.0}}), t.tie("R9.1", "IR1.OUT", "out").tie("R9.2", "IR1.GND", "ground");
        if (t.begin()) t.go(0.02), high = t.out();
        if (std::fabs(high - 2.5) > 0.02) bad += say(" with 30 k%s to ground its output is at %.3f V;", kOhm, high);
        bad += t.bad;
    }
    // Too little supply, too much, a hand before it.
    int deaf = 0;
    for (int how = 0; how < 3; ++how) {
        RayTrial t(how == 0 ? 2.0 : how == 1 ? 7.5 : 5.0);
        t.remote(0).set("IR1", "covered", how == 2 ? 1.0 : 0.0);
        if (!t.begin()) { bad += t.bad; continue; }
        t.go(how == 1 ? 0.3 : 0.02), t.hold(5), t.go(0.08), t.hold(0);
        const bool burnt = t.l.device(t.ir)->burnt;
        if (t.edges.empty() && burnt == (how == 1) && (how != 2 || t.words() == "no light gets in")) ++deaf;
        else bad += say(" %s: %d changes, '%s'%s;", how == 0 ? "at 2 V" : how == 1 ? "at 7.5 V" : "covered", static_cast<int>(t.edges.size()), t.words().c_str(), burnt ? ", destroyed" : "");
    }
    result(bad.empty() && kinds == ckt::kRemoteKinds && deaf == 3, "Infrared receiver: as its data sheet says",
           say("%d remote controls understood at 2 m; it answers after %.1f to %.1f periods, its flashes are %.1f to %.1f periods longer; it reaches %.1f m in the dark, %.1f m in a room, %.1f m by day, %.1f m in the sun; receivers for 30 to 56 kHz hear 38 kHz from %s m; %.2f mA%s",
               kinds, soonest, latest, shortest, longest, dark, room, day, sun, reaches.c_str(), 1e3 * idle, bad.c_str()));
}

// An LED instead of a remote control: it has to flicker at the right frequency, and to pause.
void testRayLamp() {
    std::string bad;
    double      first = 0.0, let = 0.0;
    {
        // 38 kHz without an end: it answers after ten periods, and after 25 ms it takes that for a lamp.
        RayTrial t(5.0, 1.0);
        t.lamp(38e3);
        if (t.begin()) t.go(0.06);
        if (t.edges.size() != 2) bad += say(" light that never pauses: %d changes;", static_cast<int>(t.edges.size()));
        else first = 1e6 * t.edges[0], let = 1e3 * t.edges[1];
        if (t.edges.size() == 2 && (first < 7e6 / 38e3 || first > 15e6 / 38e3 || let < 15.0 || let > 40.0)) bad += say(" it answers after %.0f us and lets go after %.1f ms;", first, let);
        if (t.words() != "ignores a light that never pauses" || t.l.device(t.ir)->seen(ckt::kDeaf) < 0.5) bad += " it says '" + t.words() + "';";
        if (rayHints(t.l).find("D1 never pauses, and so IR1 ignores it, as it does with lamps.") == std::string::npos) bad += " no hint for light that never pauses: " + rayHints(t.l) + ";";
        bad += t.bad;
    }
    double slow = 0.0;
    {
        // 980 times a second, as analogWrite() does it: nothing, and it tells why.
        RayTrial t(5.0, 1.0);
        t.lamp(980.0, 50.0);
        if (t.begin()) t.go(0.35);
        slow = t.l.device(t.ir)->seen(ckt::kFlicker);
        if (rayHints(t.l).find("D1 flickers at 980 Hz, and IR1 hears only 38 kHz.") == std::string::npos) bad += " no hint for light of 980 Hz: " + rayHints(t.l) + ";";
        if (!t.edges.empty() || std::fabs(slow - 980.0) > 10.0 || t.words() != "ignores light that flickers at 980 Hz") bad += say(" light of 980 Hz: %d changes, %.0f Hz, '%s';", static_cast<int>(t.edges.size()), slow, t.words().c_str());
        bad += t.bad;
    }
    {
        // An LED that simply shines.
        RayTrial t(5.0, 1.0);
        t.d.put(Is::Resistor, "R1", 36, 20, 0, {{"ohms", 100.0}}), t.d.put(Is::Led, "D1", 44, 23, 1, {{"colour", 6.0}, {"volts", 1.2}, {"amps", 0.05}, {"rs", 1.5}});
        t.tie("IR1.VCC", "R1.1", "supply"), t.d.wire("R1.2 44,20 D1.A"), t.d.wire("D1.K 44,30"), t.d.ground(44, 30);
        if (t.begin()) t.go(0.3);
        if (!t.edges.empty() || t.l.device(t.ir)->seen(ckt::kGlow) < 0.5 || t.l.device(t.ir)->seen(ckt::kFlicker) != 0.0) bad += say(" an LED that shines: %d changes, '%s';", static_cast<int>(t.edges.size()), t.words().c_str());
        if (rayHints(t.l).find("D1 shines steadily, and IR1 ignores that.") == std::string::npos) bad += " no hint for an LED that shines: " + rayHints(t.l) + ";";
        bad += t.bad;
    }
    double weak = 0.0;
    {
        // The right light from too far away: it says how much is missing. 37 mA make 22 mW/sr, of which 56 uW/m2 arrive after
        // 20 m, and it needs 150.
        RayTrial t(5.0, 20.0);
        t.lamp(38e3, 50.0);
        if (t.begin()) t.go(0.05);
        weak = t.l.device(t.ir)->seen(ckt::kFaint);
        if (rayHints(t.l).find(say("The light at IR1 is too weak: %ld %% of what it needs.", std::lround(100.0 * weak))) == std::string::npos) bad += " no hint for light that is too weak: " + rayHints(t.l) + ";";
        const double amps = (5.0 - 1.2) / 102.5, theory = 0.6 * amps / 400.0 * 2.0 / ckt::kPi / (0.15e-3 * 2.0 / ckt::kPi);
        if (!t.edges.empty() || std::fabs(weak / theory - 1.0) > 0.15 || t.words().find("too weak") != 0) bad += say(" from 20 m: %d changes, %.3f of what it needs instead of %.3f, '%s';", static_cast<int>(t.edges.size()), weak, theory, t.words().c_str());
        bad += t.bad;
    }
    result(bad.empty(), "Infrared receiver: an LED has to flicker as it expects, and to pause",
           say("38 kHz: it answers after %.0f us, and after %.1f ms it takes that for a lamp; 980 Hz: nothing, and it says %.0f Hz; steady light: nothing; from 20 m: %.0f %% of what it needs%s", first, let, slow, 100.0 * weak, bad.c_str()));
}

// ---- Programs that listen and send -----------------------------------------------------------------------------------------------------------
// A computer with a receiver at one of its pins and a remote control before that; or with an infrared LED of its own.
struct Rayed : Handled {
    Rayed(Is is, const std::string& program) : Handled(is, program) {}
    Rayed& hears(const char* pin, int kind = 0, double metres = 2.0) {
        with(Is::Infrared, "IR1", std::string("OUT=") + pin + " GND=GND VCC=VDD", {{"metres", 0.5}, {"lux", 0.0}});
        r.part(Is::Remote, "RC1", {{"kind", static_cast<double>(kind)}, {"metres", metres}});
        return *this;
    }
    Rayed& shines(const char* pin, double ohms = 220.0) {
        with(Is::Resistor, "R1", std::string("1=") + pin + " 2=LA", {{"ohms", ohms}});
        with(Is::Led, "D1", "A=LA K=GND", {{"colour", 6.0}, {"volts", 1.2}, {"amps", 0.02}});
        return *this;
    }
    Rayed& file(const char* name, const std::string& text) {
        partOf(r.d.sheet, "PC1").files.put(name, text);
        return *this;
    }
    // A key is held so long, and then the program has some time.
    void tap(int key, double held = 0.03, double then = 0.17) {
        l.hold(partOf(s, "RC1").id, key, 0.0, 0.0), go(held);
        l.hold(partOf(s, "RC1").id, 0, 0.0, 0.0), go(then);
    }
    bool prints(const std::string& want) { return differs(said(), want).empty(); }
    std::string hints() const { return rayHints(l); }
};

// What it has heard: the language, the address and the command, and whether that is the key staying down.
const char* const kRayTells = R"cpp(#include <IRremote.hpp>
void setup() {
  Serial.begin(115200);
  IrReceiver.begin(2);
}
void loop() {
  if (!IrReceiver.decode()) return;
  IRData& d = IrReceiver.decodedIRData;
  Serial.print(getProtocolString(d.protocol));
  Serial.print(' ');
  Serial.print(d.address, HEX);
  Serial.print(' ');
  Serial.print(d.command, HEX);
  Serial.println(d.flags & IRDATA_FLAGS_IS_REPEAT ? " again" : "");
  IrReceiver.resume();
}
)cpp";

// Arduino's library IRremote: as it was for years, and as it is now.
void testRayArduino() {
    std::string bad;
    {
        // The sketch of every old guide. A key that stays down gives FFFFFFFF.
        Rayed h(Is::Uno, R"cpp(#include <IRremote.h>
int RECV_PIN = 11;
IRrecv irrecv(RECV_PIN);
decode_results results;
void setup() {
  Serial.begin(9600);
  irrecv.enableIRIn();
}
void loop() {
  if (irrecv.decode(&results)) {
    Serial.println(results.value, HEX);
    irrecv.resume();
  }
}
)cpp");
        h.hears("~11").begin(), h.go(0.05), h.tap(3, 0.15), h.tap(13, 0.03);
        h.says("the old way", "FFE21D\nFFFFFFFF\nFF30CF\n"), bad += h.bad;
    }
    // All six remote controls, each with its first key; the last one of them is held for a while.
    const char* const first[] = {"NEC 0 45\n", "NEC 0 18\n", "Samsung 7 2\n", "Sony 1 15\nSony 1 15\nSony 1 15\n", "RC5 0 C\n", "RC6 0 C\n"};
    int               kinds = 0;
    for (int kind = 0; kind < ckt::kRemoteKinds; ++kind) {
        Rayed h(Is::Uno, kRayTells);
        h.hears("2", kind).begin(), h.go(0.05), h.tap(1, 0.03, 0.3);
        if (differs(h.said(), first[kind]).empty() && h.bad.empty()) ++kinds;
        else bad += std::string(" ") + ckt::remoteKind(kind).name + ":" + differs(h.said(), first[kind]) + h.bad;
    }
    {
        Rayed h(Is::Uno, kRayTells);
        h.hears("2", 2).begin(), h.go(0.05), h.tap(12, 0.3, 0.2);  // (Samsung says it all once more, every 110 ms)
        h.says("a key of a Samsung that stays down", "Samsung 7 7\nSamsung 7 7 again\nSamsung 7 7 again\n"), bad += h.bad;
    }
    {
        // What the library prints itself, letter by letter as its documentation shows it for this key.
        Rayed h(Is::Uno, R"cpp(#include <IRremote.hpp>
void setup() {
  Serial.begin(115200);
  IrReceiver.begin(2, ENABLE_LED_FEEDBACK);
}
void loop() {
  if (!IrReceiver.decode()) return;
  IrReceiver.printIRResultShort(&Serial);
  IrReceiver.printIRSendUsage(&Serial);
  IrReceiver.printIRResultMinimal(&Serial);
  Serial.println();
  IrReceiver.resume();
}
)cpp");
        h.hears("2").probe("led", "PC1.13").begin(), h.go(0.05), h.tap(10, 0.03);
        h.says("its own words", "Protocol=NEC Address=0x0 Command=0x16 Raw-Data=0xE916FF00 32 bits LSB first\nSend with: IrSender.sendNEC(0x0, 0x16, <numberOfRepeats>);\nP=8 A=0x0 C=0x16 Raw=0xE916FF00\n");
        h.l.hold(partOf(h.s, "RC1").id, 10, 0.0, 0.0), h.go(0.004);  // (in the long flash at the head its LED is lit)
        if (h.volts("led") < 4.0) bad += say(" the LED at pin 13 does not follow the light: %.2f V;", h.volts("led"));
        bad += h.bad;
    }
    {
        // It sends, and hears itself: an infrared LED at pin 3, which is where the library wants it.
        Rayed h(Is::Uno, R"cpp(#include <IRremote.hpp>
int n = 0;
void setup() {
  Serial.begin(115200);
  IrSender.begin(3);
  IrReceiver.begin(2);
  delay(20);  // (the library takes a message only after 8 ms of darkness)
}
void look() {
  for (int k = 0; k < 60; k++) {
    if (IrReceiver.decode()) {
      IRData& d = IrReceiver.decodedIRData;
      Serial.print(getProtocolString(d.protocol));
      Serial.print(' ');
      Serial.print(d.address, HEX);
      Serial.print(' ');
      Serial.println(d.command, HEX);
      IrReceiver.resume();
    }
    delay(1);
  }
}
void loop() {
  switch (n++) {
    case 0: IrSender.sendNEC(0x00, 0x34, 0); break;
    case 1: IrSender.sendSony(0x1, 0x15, 0, 12); break;
    case 2: IrSender.sendSamsung(0x7, 0x2, 0); break;
    case 3: IrSender.sendRC5(0x5, 0x35, 0); break;
    case 4: IrSender.sendRC6(0x1, 0x42, 0); break;
    case 5: IrSender.sendPanasonic(0xB, 0x10, 0); break;
    case 6: IrSender.sendJVC(0x3, 0x17, 0); break;
    case 7: IrSender.sendLG(0x88, 0xC005, 0); break;
    case 8: IrSender.sendDenon(0x4, 0x28, 0); break;
    case 9: IrSender.sendNEC(0xFFA25D, 32); break;
    default: return;
  }
  look();
}
)cpp");
        h.with(Is::Infrared, "IR1", "OUT=2 GND=GND VCC=VDD", {{"metres", 0.5}, {"lux", 0.0}});
        h.shines("~3").begin(), h.go(1.6);
        h.says("what it sends itself", "NEC 0 34\nSony 1 15\nSamsung 7 2\nRC5 5 35\nRC6 1 42\nPanasonic B 10\nJVC 3 17\nLG 88 C005\nDenon 4 28\nNEC 0 45\n"), bad += h.bad;
        if (!h.hints().empty()) bad += " hints: " + h.hints();
    }
    result(bad.empty() && kinds == ckt::kRemoteKinds, "Arduino hears remote controls and sends like one, with IRremote",
           say("the sketch of the old guides; %d remote controls, each named rightly; a key that stays down; the library's own words; ten messages in nine languages sent by an LED and heard again%s", kinds, bad.c_str()));
}

// The other ways to write it: a small library for an Arduino, the one for the ESP32, MicroPython, and the Raspberry Pi's system.
void testRayLibraries() {
    std::string bad;
    {
        Rayed h(Is::Uno, R"cpp(#define IR_RECEIVE_PIN 2
#include "TinyIRReceiver.hpp"
void setup() {
  Serial.begin(115200);
  Serial.println(F("START " __FILE__));
  initPCIInterruptForTinyReceiver();
  Serial.println(F("Ready to receive NEC IR signals"));
}
void loop() {
  if (TinyReceiverDecode()) {
    printTinyReceiverResultMinimal(&Serial);
  }
}
)cpp");
        h.hears("2").begin(), h.go(0.05), h.tap(3, 0.15);
        h.says("TinyIRReceiver", "START sketch.ino\nReady to receive NEC IR signals\nA=0x0 C=0x47\nA=0x0 C=0x47 R\n"), bad += h.bad;
    }
    {
        // It is told of every message by a function of the sketch, and answers with its own LED.
        Rayed h(Is::Uno, R"cpp(#include <Arduino.h>
#define IR_RECEIVE_PIN 2
#define USE_CALLBACK_FOR_TINY_RECEIVER
#include "TinyIRReceiver.hpp"
#include "TinyIRSender.hpp"
volatile int count = 0;
volatile uint8_t command = 0;
void setup() {
  Serial.begin(115200);
  if (!initPCIInterruptForTinyReceiver()) Serial.println(F("No interrupt"));
}
void loop() {
  static int seen = 0;
  if (seen != count) {
    seen = count;
    Serial.print(seen);
    Serial.print(' ');
    Serial.println(command, HEX);
    if (seen == 1) sendNEC(3, 0, 11, 1);
  }
}
void handleReceivedTinyIRData() {
  ++count;
  command = TinyIRReceiverData.Command;
}
)cpp");
        h.hears("2").shines("~3").begin(), h.go(0.05), h.tap(3, 0.03, 0.4);
        h.says("TinyIRReceiver with a function of the sketch", "1 47\n2 B\n3 B\n"), bad += h.bad;
    }
    {
        Rayed h(Is::Esp32, R"cpp(#include <Arduino.h>
#include <assert.h>
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRutils.h>
const uint16_t kRecvPin = 15;
IRrecv irrecv(kRecvPin);
decode_results results;
void setup() {
  Serial.begin(115200);
  assert(irutils::lowLevelSanityCheck() == 0);
  irrecv.enableIRIn();
}
void loop() {
  if (irrecv.decode(&results)) {
    Serial.print(typeToString(results.decode_type, results.repeat));
    Serial.print(' ');
    serialPrintUint64(results.value, HEX);
    Serial.printf(" %d bits, address %x, command %x\n", results.bits, results.address, results.command);
    Serial.print(resultToHumanReadableBasic(&results));
    irrecv.resume();
  }
}
)cpp");
        partOf(h.r.d.sheet, "PC1").put("language", 1.0);
        h.hears("D15").begin(), h.go(0.05), h.tap(3, 0.15);
        h.says("IRremoteESP8266", "NEC FFE21D 32 bits, address 0, command 47\nProtocol  : NEC\nCode      : 0xFFE21D (32 Bits)\nNEC (Repeat) FFFFFFFFFFFFFFFF 0 bits, address 0, command 0\nProtocol  : NEC (Repeat)\nCode      : 0xFFFFFFFFFFFFFFFF (0 Bits)\n");
        bad += h.bad;
    }
    {
        // It sends every language that it knows and hears itself.
        Rayed h(Is::Esp32, R"cpp(#include <Arduino.h>
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRutils.h>
IRsend irsend(4);
IRrecv irrecv(15);
decode_results results;
int k = 0;
void setup() {
  irsend.begin();
  Serial.begin(115200);
  irrecv.enableIRIn();
}
void loop() {
  switch (k++) {
    case 0: irsend.sendNEC(0x00FFE01FUL); break;
    case 1: irsend.sendSony(0xa90, 12, 0); break;
    case 2: irsend.sendSAMSUNG(0xE0E040BF); break;
    case 3: irsend.sendRC5(irsend.encodeRC5(5, 35)); break;
    case 4: irsend.sendRC6(irsend.encodeRC6(1, 0x42), 20); break;
    case 5: irsend.sendJVC(irsend.encodeJVC(3, 0x17)); break;
    case 6: irsend.sendLG(irsend.encodeLG(0x88, 0xC005)); break;
    case 7: irsend.sendNEC(irsend.encodeNEC(0x1234, 0x45)); break;
    default: return;
  }
  delay(20);
  while (irrecv.decode(&results)) {
    Serial.print(typeToString(results.decode_type, results.repeat));
    Serial.print(' ');
    serialPrintUint64(results.value, HEX);
    Serial.printf(" %d bits, address %x, command %x\n", results.bits, results.address, results.command);
    irrecv.resume();
  }
}
)cpp");
        partOf(h.r.d.sheet, "PC1").put("language", 1.0);
        h.with(Is::Infrared, "IR1", "OUT=D15 GND=GND VCC=VDD", {{"metres", 0.5}, {"lux", 0.0}});
        h.shines("D4", 100.0).begin(), h.go(1.0);
        h.says("IRremoteESP8266 sends", "NEC FFE01F 32 bits, address 0, command 7\nSONY A90 12 bits, address 1, command 15\nSAMSUNG E0E040BF 32 bits, address 7, command 2\nRC5 163 12 bits, address 5, command 23\nRC6 142 20 bits, address 1, command 42\n"
                                        "JVC C0E8 16 bits, address 3, command 17\nLG 88C0051 28 bits, address 88, command c005\nNEC 2C48A25D 32 bits, address 1234, command 45\n");
        bad += h.bad;
    }
    {
        Rayed h(Is::Pico, R"py(import time
from machine import Pin
from ir_rx.print_error import print_error
from ir_rx.nec import NEC_8

def callback(data, addr, ctrl):
    if data < 0:
        print("Repeat code.")
    else:
        print("Data 0x{:02x} Addr 0x{:04x} Ctrl 0x{:02x}".format(data, addr, ctrl))

ir = NEC_8(Pin(15, Pin.IN), callback)
ir.error_function(print_error)
while True:
    time.sleep_ms(500)
)py");
        h.hears("GP15").begin(), h.go(0.05), h.tap(3, 0.15), h.tap(5, 0.03);
        h.says("MicroPython's ir_rx", "Data 0x47 Addr 0x0000 Ctrl 0x00\nRepeat code.\nData 0x40 Addr 0x0000 Ctrl 0x00\n"), bad += h.bad;
    }
    {
        // And its ir_tx: what one class sends, the other one of the same language has to take.
        Rayed h(Is::Pico, R"py(import time
from machine import Pin
from ir_tx.nec import NEC
from ir_tx.sony import SONY_12
from ir_tx.philips import RC5, RC6_M0
import ir_rx.nec, ir_rx.sony, ir_rx.philips
led = Pin(17, Pin.OUT, value=0)
eye = Pin(15, Pin.IN)
def came(data, addr, ctrl, name):
    print(name, hex(data), hex(addr), ctrl)
for name, tx, rx, what in (("NEC", NEC, ir_rx.nec.NEC_8, (1, 0x45)), ("Sony", SONY_12, ir_rx.sony.SONY_12, (1, 0x15)),
                           ("RC5", RC5, ir_rx.philips.RC5_IR, (5, 0x23, 1)), ("RC6", RC6_M0, ir_rx.philips.RC6_M0, (1, 0x42))):
    listener = rx(eye, came, name)
    sender = tx(led)
    sender.transmit(*what)
    print(name, "busy", sender.busy())
    time.sleep_ms(150)
    listener.close()
try:
    NEC(led).transmit(0x12345, 1, 0, True)
except ValueError as e:
    print(e)
)py");
        h.with(Is::Infrared, "IR1", "OUT=GP15 GND=GND VCC=VDD", {{"metres", 0.5}, {"lux", 0.0}});
        h.shines("GP17", 100.0).begin(), h.go(0.8);
        h.says("MicroPython's ir_tx", "NEC busy True\nNEC 0x45 0x1 0\nSony busy True\nSony 0x15 0x1 0\nRC5 busy True\nRC5 0x23 0x5 1\nRC6 busy True\nRC6 0x42 0x1 0\n('Address out of range', 74565)\n"), bad += h.bad;
    }
    const char* const config = "# For more options see http://rptl.io/configtxt\n[all]\ndtoverlay=gpio-ir,gpio_pin=17\ndtoverlay=gpio-ir-tx,gpio_pin=18\n";
    const char* const table  = "[[protocols]]\nname = \"small remote control\"\nprotocol = \"nec\"\n[protocols.scancodes]\n0x45 = \"KEY_CHANNELDOWN\"\n0x46 = \"KEY_CHANNEL\"\n0x47 = \"KEY_CHANNELUP\"\n0x40 = \"KEY_NEXTSONG\"\n";
    {
        // The Raspberry Pi: its system listens, and a program reads keys as from a keyboard.
        Rayed h(Is::Pi4, R"py(import asyncio, os
from evdev import InputDevice, ecodes, KeyEvent, categorize, list_devices
print(list_devices())
os.system("ir-keytable -c -w remote.toml")
async def main():
    dev = InputDevice("/dev/input/event0")
    print(dev.name)
    async for e in dev.async_read_loop():
        if e.type == ecodes.EV_MSC and e.code == ecodes.MSC_SCAN:
            print("scancode", hex(e.value))
        elif e.type == ecodes.EV_KEY:
            k = categorize(e)
            if k.keystate == KeyEvent.key_down: print("down", k.keycode)
            elif k.keystate == KeyEvent.key_hold: print("hold", k.keycode)
            elif k.keystate == k.key_up: print("up", k.keycode, dev.active_keys())
asyncio.run(main())
)py");
        h.file("config.txt", config).file("remote.toml", table);
        h.hears("GPIO17").begin(), h.go(0.1), h.tap(3, 0.03, 0.4), h.tap(5, 0.75, 0.4);
        // Held for 0.75 s: the message and six short ones after it, 110 ms apart. The system knows of each one when the next begins,
        // and of the last one after 125 ms of darkness; 235 ms later it takes the key for let go. From half a second after the
        // first one it says "hold" itself, eight times a second: that makes four of them.
        h.says("the Raspberry Pi's evdev", "['/dev/input/event0']\nOld keytable cleared\nRead remote.toml table\nWrote 4 keycode(s) to driver\nProtocols changed to nec \ngpio_ir_recv\nscancode 0x47\ndown KEY_CHANNELUP\nup KEY_CHANNELUP []\n"
                                           "scancode 0x40\ndown KEY_NEXTSONG\nscancode 0x40\nscancode 0x40\nscancode 0x40\nscancode 0x40\nhold KEY_NEXTSONG\nscancode 0x40\nhold KEY_NEXTSONG\nscancode 0x40\nhold KEY_NEXTSONG\nhold KEY_NEXTSONG\nup KEY_NEXTSONG []\n");
        bad += h.bad;
    }
    {
        // Without the line in config.txt there is no such device, and the program is told so as on a real one.
        Rayed h(Is::Pi4, "import evdev, time\nprint(evdev.list_devices())\ntry:\n    evdev.InputDevice('/dev/input/event0')\nexcept OSError as e:\n    print(e)\nwhile True:\n    time.sleep(1)\n");
        h.hears("GPIO17").begin(), h.go(0.7);
        h.says("a Raspberry Pi that was not told of its receiver", "[]\n[Errno 2] No such file or directory: '/dev/input/event0'\n");
        if (h.hints().find("The system of PC1 does not know of IR1.") == std::string::npos) bad += " no hint about config.txt: " + h.hints();
        bad += h.bad;
    }
    {
        // ir-ctl sends through an LED, and the Pi's own receiver takes it.
        Rayed h(Is::Pi4, R"py(import os, subprocess, time
from threading import Thread
from evdev import InputDevice, ecodes
os.system("sudo ir-keytable -p all")
dev = InputDevice("/dev/input/event0")
def listen():
    for e in dev.read_loop():
        if e.type == ecodes.EV_MSC: print("   came:", hex(e.value))
Thread(target=listen, daemon=True).start()
for code in ("nec:0x45", "necx:0x123445", "sony12:0x10015", "rc5:0x523", "rc6_0:0x142", "jvc:0x317"):
    print(code, subprocess.run(["ir-ctl", "-S", code]).returncode)
    time.sleep(0.3)
print(subprocess.run("ir-ctl -S foo:1", shell=True, capture_output=True, text=True))
)py");
        h.file("config.txt", config);
        h.with(Is::Infrared, "IR1", "OUT=GPIO17 GND=GND VCC=VDD", {{"metres", 0.5}, {"lux", 0.0}});
        h.shines("GPIO18", 100.0).begin(), h.go(2.6);
        h.says("the Raspberry Pi's ir-ctl", "Protocols changed to nec sony rc-5 rc-6 jvc sharp \nnec:0x45 0\n   came: 0x45\nnecx:0x123445 0\n   came: 0x123445\nsony12:0x10015 0\n   came: 0x10015\nrc5:0x523 0\n   came: 0x523\nrc6_0:0x142 0\n   came: 0x142\n"
                                            "jvc:0x317 0\n   came: 0x317\nCompletedProcess(args='ir-ctl -S foo:1', returncode=1, stdout='', stderr=\"error: invalid scancode argument 'foo:1'\\n\")\n");
        bad += h.bad;
    }
    result(bad.empty(), "The other libraries for remote controls: TinyIR, IRremoteESP8266, MicroPython, and the Raspberry Pi's own", "two sketches with TinyIRReceiver, two for the ESP32, ir_rx and ir_tx on a Pico, evdev with a table of keys, ir-ctl that sends" + bad);
}

// What takes its timer away, and what a sketch's own mistakes do.
void testRayTimers() {
    std::string bad;
    for (int mended = 0; mended < 2; ++mended) {
        // tone() needs the timer with which the library measures the flashes. After it the library has to be told to go on.
        Rayed h(Is::Uno, std::string(mended ? "#define MENDED\n" : "") + R"cpp(#include <IRremote.hpp>
void setup() {
  Serial.begin(115200);
  IrReceiver.begin(11);
}
void loop() {
  if (!IrReceiver.decode()) return;
  Serial.println(IrReceiver.decodedIRData.protocol == NEC ? IrReceiver.decodedIRData.command : -1, HEX);
  IrReceiver.resume();
  if (IrReceiver.decodedIRData.command == 0x46) {
    tone(8, 1000, 100);
    delay(120);
#ifdef MENDED
    IrReceiver.restartTimer();
#endif
  }
}
)cpp");
        h.hears("~11").begin(), h.go(0.05), h.tap(1), h.tap(2, 0.03, 0.3);
        const bool before = h.hints().find("has taken the timer") != std::string::npos;
        h.tap(3), h.tap(4);
        const std::string said = h.said();
        const bool        told = h.hints().find("tone() has taken the timer with which PC1 measures the flashes.") != std::string::npos;
        if (mended ? !h.prints("45\n46\n47\n44\n") || told || before : !h.prints("45\n46\n") || !told)
            bad += std::string(mended ? " with restartTimer():" : " after tone():") + " it prints " + said + (told ? "and is told of the timer;" : "and no hint;") + " (" + h.hints() + ")";
        bad += h.bad;
    }
    {
        // analogWrite() at pin 3 or 11 does the same, at pin 9 it does not.
        Rayed h(Is::Uno, R"cpp(#include <IRremote.hpp>
void setup() {
  Serial.begin(115200);
  IrReceiver.begin(2);
}
void loop() {
  if (!IrReceiver.decode()) return;
  Serial.println(IrReceiver.decodedIRData.protocol == NEC ? IrReceiver.decodedIRData.command : -1, HEX);
  if (IrReceiver.decodedIRData.command == 0x45) analogWrite(9, 128);
  if (IrReceiver.decodedIRData.command == 0x46) analogWrite(3, 200);
  IrReceiver.resume();
}
)cpp");
        h.hears("2").begin(), h.go(0.05), h.tap(1), h.tap(3), h.tap(2), h.tap(4), h.tap(5);
        if (!h.prints("45\n47\n46\n") || h.hints().find("analogWrite() at pin 3 has taken the timer with which PC1 measures the flashes.") == std::string::npos) bad += " analogWrite(): it prints " + h.said() + "(" + h.hints() + ")";
        bad += h.bad;
    }
    {
        // A program that never calls resume() hears one message, and the hint says so.
        Rayed h(Is::Uno, "#include <IRremote.hpp>\nvoid setup() {\n  Serial.begin(115200);\n  IrReceiver.begin(2);\n}\nvoid loop() {\n  if (IrReceiver.decode()) Serial.println(IrReceiver.decodedIRData.command, HEX);\n  delay(50);\n}\n");
        h.hears("2").begin(), h.go(0.05), h.tap(1), h.tap(2), h.tap(3);
        if (h.said().rfind("45\n45\n", 0) != 0 || h.said().find("46") != std::string::npos || h.hints().find("PC1 has read one message, and hears no other since.") == std::string::npos) bad += " without resume(): " + h.said() + "(" + h.hints() + ")";
        bad += h.bad;
    }
    {
        // A program that listens at another pin than the one that is wired.
        Rayed h(Is::Uno, "#include <IRremote.hpp>\nvoid setup() {\n  Serial.begin(115200);\n  IrReceiver.begin(11);\n}\nvoid loop() {\n  if (IrReceiver.decode()) Serial.println(IrReceiver.decodedIRData.command, HEX), IrReceiver.resume();\n}\n");
        h.hears("2").begin(), h.go(0.05), h.tap(1, 0.03, 0.5);
        if (!h.said().empty() || h.hints().find("The program listens at PC1.~11, but OUT of IR1 leads to PC1.2.") == std::string::npos) bad += " the wrong pin: " + h.said() + "(" + h.hints() + ")";
        bad += h.bad;
    }
    {
        // Only Sony is wanted, and a remote control of NEC is there.
        Rayed h(Is::Uno, "#define DECODE_SONY\n#include <IRremote.hpp>\nvoid setup() {\n  Serial.begin(115200);\n  IrReceiver.begin(2);\n}\nvoid loop() {\n  if (IrReceiver.decode()) Serial.println(getProtocolString(IrReceiver.decodedIRData.protocol)), IrReceiver.resume();\n}\n");
        h.hears("2").begin(), h.go(0.05), h.tap(1, 0.03, 0.5);
        if (!h.prints("UNKNOWN\n") || h.hints().find("The last message was NEC, which the program of PC1 does not take.") == std::string::npos) bad += " another language: " + h.said() + "(" + h.hints() + ")";
        bad += h.bad;
    }
    {
        // The address of a constant, which has no place of its own until somebody asks for it.
        Rayed h(Is::Uno, R"cpp(#include <TM1637Display.h>
TM1637Display digits(4, 5);
uint8_t d = 0x63;
const uint8_t E = 0x63;
const int SEVEN = 7;
void show(const int *p) { Serial.println(*p); }
void setup() {
  Serial.begin(115200);
  digits.setSegments(&d, 1, 3);
  Serial.println("one");
  show(&SEVEN);
  const long BIG = 70000;
  const long *q = &BIG;
  Serial.println(*q + 1);
  digits.setSegments(&E, 1, 3);
  Serial.println("two");
  Serial.println(5 & SEVEN);
}
void loop() {}
)cpp");
        h.begin(), h.go(0.1);
        h.says("the address of a constant", "one\n7\n70001\ntwo\n5\n"), bad += h.bad;
    }
    result(bad.empty(), "Remote controls: what goes wrong in a sketch is told", "tone() and analogWrite() take the timer, restartTimer() gives it back; no resume(); the wrong pin; another language; and a constant has an address" + bad);
}

// ---- What is told when something is wrong ----------------------------------------------------------------------------------------------------
void testRayHints() {
    std::string bad;
    auto        has = [&](const char* what, const std::string& hints, const char* want, bool there = true) {
        if ((hints.find(want) != std::string::npos) != there) bad += std::string(" ") + what + (there ? ": no hint '" : ": the hint '") + want + (there ? "' among: " : "' is there: ") + hints + ";";
    };
    {
        // Somebody sends and nobody listens; and the other way round. With both, nothing is to be said.
        Draft d{"", ""};
        d.put(Is::Remote, "RC1", 0, 0, 0, {});
        Sheet s = d.done();
        Live  alone;
        alone.update(s), alone.run(0.02, kPatience);
        has("a remote control alone", rayHints(alone), "Nobody hears RC1: there is no infrared receiver here.");
        RayTrial t;
        if (t.begin()) t.go(0.02);
        has("a receiver alone", rayHints(t.l), "Nothing here sends light to IR1.");
        RayTrial both;
        both.remote(0), both.d.put(Is::Resistor, "R9", 10, -12, 0, {{"ohms", 1e5}}), both.tie("R9.1", "IR1.OUT", "out").tie("R9.2", "IR1.VCC", "supply");
        if (both.begin()) both.go(0.02), both.hold(3), both.go(0.1), both.hold(0), both.go(0.05);
        if (!rayHints(both.l).empty()) bad += " a remote control and a receiver: " + rayHints(both.l) + ";";
        bad += t.bad + both.bad;
    }
    for (int right = 0; right < 2; ++right) {
        // A receiver on 5 V lifts its output to 5 V, and a Pico is made for 3.3 V.
        Rayed h(Is::Pico, "import time\nfrom machine import Pin\neye = Pin(15, Pin.IN)\nwhile True:\n    time.sleep_ms(100)\n");
        h.with(Is::Infrared, "IR1", right ? "OUT=GP15 GND=GND VCC=VDD" : "OUT=GP15 GND=GND VCC=V5", {{"metres", 0.5}, {"lux", 0.0}}), h.r.part(Is::Remote, "RC1", {});
        h.begin(), h.go(0.1);
        has(right ? "a receiver on 3.3 V at a Pico" : "a receiver on 5 V at a Pico", h.hints(), "PC1 is made for 3.3 V.", !right), bad += h.bad;
        if (!right && h.hints().find("IR1 lifts OUT to 5") == std::string::npos) bad += " the hint does not say how high: " + h.hints() + ";";
    }
    {
        // A sketch that sleeps for two seconds between its looks: what comes meanwhile is lost.
        Rayed h(Is::Uno, "#include <IRremote.hpp>\nvoid setup() {\n  Serial.begin(115200);\n  IrReceiver.begin(2);\n}\nvoid loop() {\n  delay(2000);\n  if (IrReceiver.decode()) {\n    Serial.println(IrReceiver.decodedIRData.command, HEX);\n"
                         "    IrReceiver.resume();\n  }\n}\n");
        h.hears("2").begin(), h.go(0.05), h.tap(1), h.tap(2), h.tap(3), h.tap(4);
        has("a sketch that sleeps", h.hints(), "Messages come, but the program of PC1 does not fetch them."), bad += h.bad;
    }
    const char* const listens = "from evdev import InputDevice, ecodes\ndev = InputDevice('/dev/input/event0')\nfor e in dev.read_loop():\n    if e.type == ecodes.EV_KEY: print(e.code, e.value)\n";
    {
        // The system of a Raspberry Pi listens where its config.txt says, and the wire leads elsewhere.
        Rayed h(Is::Pi4, listens);
        h.file("config.txt", "dtoverlay=gpio-ir,gpio_pin=17\n").hears("GPIO18").begin(), h.go(0.1), h.tap(1, 0.03, 0.6);
        has("another pin in config.txt", h.hints(), "The system of PC1 listens at GPIO17, but OUT of IR1 leads to PC1.GPIO18."), bad += h.bad;
    }
    // (As it comes, the system of a Raspberry Pi listens for the language of its own remote control only, RC6.)
    const std::string forNec = std::string("import os\nos.system('ir-keytable -p nec')\n") + listens;
    {
        // A key that no table names: programs that wait for keys get none.
        Rayed h(Is::Pi4, forNec);
        h.file("config.txt", "dtoverlay=gpio-ir,gpio_pin=17\n").hears("GPIO17").begin(), h.go(0.1), h.tap(1, 0.03, 0.6);
        has("a key without a name", h.hints(), "PC1 heard the key 0x45, and no table says which one that is.");
        if (!h.prints("Protocols changed to nec\n")) bad += " a key without a name is given to the program: " + h.said() + ";";
        bad += h.bad;
    }
    {
        // A remote control of Sony, and a system that listens for NEC.
        Rayed h(Is::Pi4, forNec);
        h.file("config.txt", "dtoverlay=gpio-ir,gpio_pin=17\n").hears("GPIO17", 3).begin(), h.go(0.1), h.tap(1, 0.03, 0.6);
        has("Sony at a Raspberry Pi", h.hints(), "The last message was Sony, which the program of PC1 does not take."), bad += h.bad;
    }
    {
        // And MicroPython's class for NEC.
        Rayed h(Is::Pico, "import time\nfrom machine import Pin\nfrom ir_rx.nec import NEC_8\ndef came(data, addr, ctrl):\n    print(data, addr)\nir = NEC_8(Pin(15, Pin.IN), came)\nwhile True:\n    time.sleep_ms(100)\n");
        h.hears("GP15", 3).begin(), h.go(0.1), h.tap(1, 0.03, 0.6);
        has("Sony at a class for NEC", h.hints(), "The last message was Sony, which the program of PC1 does not take."), bad += h.bad;
        if (!h.said().empty()) bad += " the class for NEC takes Sony: " + h.said() + ";";
    }
    result(bad.empty(), "Remote controls: hints for what is wired or set wrongly", "nobody listens, nobody sends, 5 V at a Pico, a sketch that sleeps, another pin in config.txt, a key without a name, another language" + bad);
}

// ---- A jump that goes on by itself ---------------------------------------------------------------------------------------------------------
// The LED of a ready circuit: a transistor switches 100 mA for it, 38,000 times a second. When it closes, its collector rises within
// nanoseconds, and nothing holds it but the LED. The trapezoidal rule swings far past the goal there: to 11.6 V in a circuit of 5 V, where
// the LED broke down backwards and stayed so. No voltage here may be above the supply's. (With the scope set to 0.2 s, as it is there,
// the shortest step is 0.1 us; with shorter ones the rise is followed step by step, and nothing swings.)
void testRaySwitching() {
    std::string bad;
    Runner      r("irtalk");
    r.go(1.99);  // (then the Arduino has waited for two seconds, and measures)
    double    top = 0.0, least = 1e9, amps = 0.0, supply = 0.0;
    int       flashes = 0;
    bool      low = false;
    const int q = r.at("Q1"), c = r.s.parts[static_cast<size_t>(q)].kind().pin("C"), r2 = r.at("R2"), ir = r.at("IR1");
    while (r.l.time() < 2.1 && r.l.engine() && const_cast<ckt::Engine*>(r.l.engine())->step(2.1)) {
        const double v = r.l.volts(q, c);
        top = std::max(top, v), least = std::min(least, v), amps = std::max(amps, std::fabs(r.l.through(r2))), supply = std::max(supply, r.l.volts(r2, 1));
        const bool now = r.l.device(ir)->seen(ckt::kClosed) > 0.5;
        flashes += now && !low, low = now;
    }
    if (r.l.time() < 2.1 - 1e-9) bad += " it stands still: " + r.l.error() + ";";
    if (top > supply + 0.02 || top < 4.5 || least > 0.3 || amps < 0.08 || amps > 0.115) bad += " out of range;";
    if (flashes != 34) bad += say(" the receiver hears %d flashes instead of the 34 of a message;", flashes);
    result(bad.empty(), "A transistor that switches an LED 38,000 times a second: nothing rises above the supply",
           say("the collector goes from %.2f to %.2f V, the supply is %.2f V; %.0f mA through the LED; the receiver hears %d flashes", least, top, supply, 1e3 * amps, flashes) + bad);
}

// ---- The ready circuits --------------------------------------------------------------------------------------------------------------------
int rayKey(int kind, int command) {  // which key sends it, from 1; 0: none
    const ckt::RemoteKind& k = ckt::remoteKind(kind);
    for (size_t i = 0; i < k.keys.size(); ++i)
        if (k.keys[i].command == command) return static_cast<int>(i) + 1;
    return 0;
}
void testRayExamples() {
    std::string bad, shown;
    {
        // The lamp: 2 is green, >|| switches it off and on, and from 20 m nothing arrives.
        Runner r("irlamp");
        auto   tap  = [&](int command, double held = 0.05, double then = 0.25) { r.l.hold(partOf(r.s, "RC1").id, rayKey(0, command), 0.0, 0.0), r.go(held), r.l.hold(partOf(r.s, "RC1").id, 0, 0.0, 0.0), r.go(then); };
        auto   mean = [&](const char* resistor) {  // mA, over 20 ms
            double sum = 0.0;
            for (int k = 0; k < 200; ++k) r.go(1e-4), sum += std::fabs(r.l.through(r.at(resistor)));
            return 1e3 * sum / 200.0;
        };
        r.go(0.3);
        const double red0 = mean("R1"), green0 = mean("R2"), blue0 = mean("R3");
        tap(0x18);
        const double red1 = mean("R1"), green1 = mean("R2"), blue1 = mean("R3");
        tap(0x43);
        const double off = mean("R1") + mean("R2") + mean("R3");
        tap(0x43);
        const double on = mean("R2");
        r.put("RC1", "metres", 20.0), tap(0x0C);
        const double far = mean("R1"), still = mean("R2");
        if (!(red0 > green0 && green0 > blue0 && blue0 > 0.05)) bad += say(" the lamp begins with %.2f, %.2f and %.2f mA of red, green and blue;", red0, green0, blue0);
        if (red1 > 0.01 || blue1 > 0.01 || green1 < 1.0) bad += say(" after 2: %.2f, %.2f and %.2f mA;", red1, green1, blue1);
        if (off > 0.01 || std::fabs(on / green1 - 1.0) > 0.05) bad += say(" >|| leaves %.2f mA, and once more %.2f mA;", off, on);
        if (far > 0.01 || std::fabs(still / green1 - 1.0) > 0.05) bad += say(" from 20 m the key 1 still comes: %.2f mA of red;", far);
        if (r.printed("UNO1").find("Protocol=NEC Address=0x0 Command=0x18 Raw-Data=0xE718FF00 32 bits LSB first") == std::string::npos) bad += " the lamp's Arduino prints: " + r.printed("UNO1").substr(0, 200) + ";";
        if (!r.l.error().empty()) bad += " " + r.l.error() + ";";
        shown += say("the lamp: %.1f mA of green after 2;", green1);
    }
    {
        // The thermometer: every two seconds a message, and the other one shows it. It follows what is measured.
        Runner r("irtalk");
        r.go(2.35);
        const std::string first = r.l.device(r.at("U2"))->screen() ? r.l.device(r.at("U2"))->screen()->words : "";
        r.put("U1", "celsius", -12.0), r.go(4.2);  // (its sensor measures every two seconds, and so does the program)
        const std::string second = r.l.device(r.at("U2"))->screen() ? r.l.device(r.at("U2"))->screen()->words : "";
        if (first != " 22\xC2\xB0" || second != "-12\xC2\xB0") bad += " the thermometer shows '" + first + "', then '" + second + "';";
        if (r.printed("ESP1").find("Protocol  : NEC") == std::string::npos) bad += " the ESP32 prints: " + r.printed("ESP1").substr(0, 200) + ";";
        if (!r.l.error().empty()) bad += " " + r.l.error() + ";";
        shown += " the thermometer: '" + first + "', '" + second + "';";
    }
    {
        // The menu: right goes on while it is held, down chooses the blind, left closes it a little, OK switches the lamp off.
        Runner r("irmenu");
        auto   tap  = [&](int command, double held, double then) { r.l.hold(partOf(r.s, "RC1").id, rayKey(1, command), 0.0, 0.0), r.go(held), r.l.hold(partOf(r.s, "RC1").id, 0, 0.0, 0.0), r.go(then); };
        auto   mean = [&] {  // mA through the lamp, over 20 ms
            double sum = 0.0;
            for (int k = 0; k < 200; ++k) r.go(1e-4), sum += std::fabs(r.l.through(r.at("R1")));
            return 1e3 * sum / 200.0;
        };
        r.go(1.0);
        const double lamp0 = mean(), blind0 = r.seen("M1", ckt::kAngle);
        tap(0x5a, 0.75, 0.5);
        const double lamp1 = mean();
        tap(0x52, 0.05, 0.4), tap(0x08, 0.05, 0.8);
        const double blind1 = r.seen("M1", ckt::kAngle);
        tap(0x1c, 0.05, 0.4);
        const double lamp2 = mean();
        const std::string want = "KEY_RIGHT\nKEY_RIGHT\nKEY_RIGHT\nKEY_RIGHT\nKEY_RIGHT\nKEY_DOWN\nKEY_LEFT\nKEY_OK\n";
        const std::string said = r.printed("PI1"), keys = said.find("KEY_") == std::string::npos ? "" : said.substr(said.find("KEY_"));
        // (60 %, then five times 5 % more: the light goes with the square of it)
        if (lamp0 < 0.3 || std::fabs(lamp1 / lamp0 - 0.85 * 0.85 / 0.36) > 0.12 || lamp2 > 0.01) bad += say(" the menu's lamp: %.2f mA, after right %.2f mA, after OK %.2f mA;", lamp0, lamp1, lamp2);
        if (std::fabs((blind1 - blind0) * 180.0 / ckt::kPi + 9.0) > 1.0) bad += say(" the blind turns by %.1f degrees;", (blind1 - blind0) * 180.0 / ckt::kPi);
        if (!differs(keys, want).empty()) bad += " the menu's keys:" + differs(keys, want) + ";";
        if (!r.l.error().empty()) bad += " " + r.l.error() + ";";
        shown += say(" the menu: the lamp from %.2f to %.2f mA, the blind by %.1f degrees", lamp0, lamp1, (blind1 - blind0) * 180.0 / ckt::kPi);
    }
    result(bad.empty(), "The ready circuits with remote controls do what they say", shown + bad);
}

// ---- While the sheet changes ---------------------------------------------------------------------------------------------------------------
void testRayMeanwhile() {
    std::string bad;
    {
        // Another remote control, another distance, another receiver, without a new start: the program goes on hearing.
        Rayed h(Is::Uno, kRayTells);
        h.hears("2").begin(), h.go(0.05), h.tap(1);
        h.put("RC1", "kind", 2.0), h.tap(1, 0.03, 0.3);
        h.put("RC1", "metres", 30.0), h.tap(2, 0.03, 0.3);
        h.put("RC1", "metres", 1.0), h.put("IR1", "carrier", 4.0), h.tap(2, 0.03, 0.3);
        h.put("IR1", "covered", 1.0), h.tap(3, 0.03, 0.3), h.put("IR1", "covered", 0.0), h.tap(3, 0.03, 0.3);
        const std::vector<ckt::RemoteKey>& keys = ckt::remoteKind(2).keys;
        h.says("values changed meanwhile", say("NEC 0 45\nSamsung 7 %X\nSamsung 7 %X\nSamsung 7 %X\n", keys[0].command, keys[1].command, keys[2].command)), bad += h.bad;
    }
    {
        // In the middle of a message a part is added: everything is built anew, and the message goes on as if nothing had been.
        Rayed h(Is::Uno, kRayTells);
        h.hears("2").begin(), h.go(0.05);
        h.l.hold(partOf(h.s, "RC1").id, 1, 0.0, 0.0), h.go(0.03);
        const long long before = h.l.engine() ? h.l.engine()->steps() : 0;
        h.s.add(makePart(Is::Resistor, {80, 80})), h.l.update(h.s);
        if (h.l.engine() && h.l.engine()->steps() >= before && before > 0) bad += " (the engine was not built anew);";
        h.go(0.07), h.l.hold(partOf(h.s, "RC1").id, 0, 0.0, 0.0), h.go(0.2);
        h.says("a part added in the middle of a message", "NEC 0 45\n"), bad += h.bad;
    }
    result(bad.empty(), "A remote control goes on while the circuit is changed", "another kind, distance and frequency, a hand before it; a part added in the middle of a message" + bad);
}

// ---- Machine code ---------------------------------------------------------------------------------------------------------------------------
// reference/chip/remote.cpp, as the compiler of the Arduino IDE has made it: it hears NEC by an interrupt and timer 1, and answers with timer 2.
const char* const kRemoteCode = R"_(:100000000C9434000C9484000C9434000C94340050
:100010000C9434000C9434000C9434000C94340090
:100020000C9434000C9434000C9434000C94340080
:100030000C9434000C9434000C9434000C94340070
:100040000C9434000C9434000C9434000C94340060
:100050000C9434000C9434000C9434000C94340050
:100060000C9434000C94340011241FBECFEFD8E060
:10007000DEBFCDBF21E0A0E0B1E001C01D92AB30FA
:10008000B207E1F70E944301FFCF9091C00095FFB6
:10009000FCCF8093C6000895CF93C82F90E024E052
:1000A000959587952A95E1F78A3058F0895C0E94EA
:1000B00045008C2F8F708A3030F0895CCF910C9482
:1000C0004500805DF4CF805DF9CF40918400509170
:1000D0008500880F991F2091840030918500241B92
:1000E000350B28173907B8F30895CF93DF93C0EB8A
:1000F000D0E02881206228830E94650088818F7D5E
:100100008883DF91CF9108951F920F920FB60F92BF
:1001100011240F931F932F933F934F935F936F93EC
:100120007F938F939F93AF93BF93209184003091DF
:1001300085008091000190910101A901481B590B94
:10014000CA01309301012093000149B120910201BD
:10015000342F347042FF45C0211116C08D5B94438B
:1001600087329342D8F0BF91AF919F918F917F9149
:100170006F915F914F913F912F911F910F910F9030
:100180000FBE0F901F901895223069F78C54934042
:100190008133924038F010920201E5CF81E08093E4
:1001A0000201E1CF809103018032E9F680910401E0
:1001B00090910501A0910601B0910701282F20958B
:1001C0002913E9CFAD0166277727242F20952B131C
:1001D000E2CF809309014093080181E080930A01F6
:1001E000DACF213099F48F559A418339914108F43F
:1001F00032E0309302011092030110920401109238
:1002000005011092060110920701ADCF223009F0CE
:10021000AACF843E59E0950750F18937904108F004
:10022000BACF8091030101E010E020E030E0082E19
:1002300004C0000F111F221F331F0A94D2F74091F0
:100240000401509105016091060170910701402B56
:10025000512B622B732B4093040150930501609343
:100260000601709307018F5F809303017CCF8C346C
:1002700043E0940708F48FCF8D37954008F08BCF7B
:1002800080910301F0CF80E190E09093C5008093CE
:10029000C40082E08093C00098E09093C100539A1C
:1002A0008093810081E08093B00099E09093B10049
:1002B00092ED9093B30096E49093B400809369001C
:1002C0008DBB789480910A018823E1F3C0910901E4
:1002D000F090080110920A018C2F0E944C0080E2DD
:1002E0000E9445008F2D0E944C008AE00E9445002C
:1002F000F0FEE8CF80E29EE40E94650080E29EE48A
:100300000E94650081E08F0D9C2F9095C82ED12C06
:10031000F12CE12C7601DD24CC24D92ACC2A80953D
:10032000F82A88E293E20E94750084E991E10E9434
:100330006500D0E0C0E082E392E00E947500D70142
:10034000C6010C2E04C0B695A795979587950A947B
:10035000D2F780FD0DC082E392E00E9465002196F5
:10036000C032D10541F782E392E00E947500AACF26
:0603700087E996E0F2CFE0
:00000001FF
)_";

void testRayChip() {
    Rayed h(Is::Uno, kRemoteCode);
    partOf(h.r.d.sheet, "PC1").put("chip", 1.0);
    h.hears("2").shines("~3", 180.0).begin(), h.go(0.05), h.tap(1, 0.03, 0.27), h.tap(3, 0.03, 0.27);
    // To 0x45 it answers with 0x46 after 40 ms, and hears that itself; 0x46 is even, so nothing follows.
    h.says("machine code", "00 45\n00 46\n00 47\n00 48\n");
    result(h.bad.empty(), "Machine code hears a remote control and answers by its own LED: interrupts, timer 1 and timer 2 of the chip", "two keys, two answers that it hears itself" + h.bad);
}

}  // namespace
