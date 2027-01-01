// =============================================================================
//  circuit/light.cpp  -  what an eye makes of red, green and blue light together
// =============================================================================
//  Three narrow spectra (632 nm, 518 nm and 466 nm at their peaks, 20, 32 and 23 nm
//  wide), weighed with the sensitivities of the eye's three receptors (CIE 1931),
//  give three colours. Light adds up, so those of a mix are their sum, each times its
//  candelas. circuit_tests_light.hpp works the numbers below out of the spectra.
// =============================================================================
#include "light.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

// One candela of each in the light of a screen's red, green and blue (sRGB, before its curve). They are purer than a screen's own:
// that is what the negative numbers say.
constexpr double kOnScreen[3][3] = {{6.379, -0.491, -0.068}, {-1.184, 1.749, 0.014}, {-1.152, -0.075, 17.984}};

// What people call a colour that lies between two of a screen's lights, by the smaller one's share of the larger one.
struct Word {
    double      upTo;
    const char *name, *tint;  // alone; of a white that leans towards it
};
constexpr Word kRedGreen[]  = {{0.03, "red", "pinkish"}, {0.13, "orange red", "pinkish"}, {0.38, "orange", "warm"}, {0.72, "amber", "warm"}, {1.01, "yellow", "warm"}};
constexpr Word kGreenRed[]  = {{0.09, "green", "greenish"}, {0.75, "yellowish green", "greenish"}, {1.01, "yellow", "warm"}};
constexpr Word kGreenBlue[] = {{0.15, "green", "greenish"}, {0.50, "bluish green", "greenish"}, {1.01, "turquoise", "bluish"}};
constexpr Word kBlueGreen[] = {{0.17, "blue", "bluish"}, {0.80, "light blue", "bluish"}, {1.01, "turquoise", "bluish"}};
constexpr Word kBlueRed[]   = {{0.08, "blue", "bluish"}, {0.40, "violet", "bluish"}, {0.75, "purple", "pinkish"}, {1.01, "magenta", "pinkish"}};
constexpr Word kRedBlue[]   = {{0.14, "red", "pinkish"}, {0.50, "pink", "pinkish"}, {1.01, "magenta", "pinkish"}};

}  // namespace

double contactVolts(const Crystal& c, double x) { return c.soft * std::asinh(x * c.deep / c.soft) + kWire * x; }

Mix mixOf(double red, double green, double blue) {
    const double cd[3] = {std::max(0.0, red), std::max(0.0, green), std::max(0.0, blue)};
    Mix          m;
    m.candela = cd[0] + cd[1] + cd[2];
    double c[3] = {};
    for (int k = 0; k < 3; ++k) {
        for (int i = 0; i < 3; ++i) c[k] += kOnScreen[i][k] * cd[i];
        c[k] = std::max(0.0, c[k]);
    }
    const double most = std::max({c[0], c[1], c[2]});
    if (!(most > 1e-9)) return m.name = "dark", m;
    for (double& x : c) x /= most;
    m.red = c[0], m.green = c[1], m.blue = c[2];
    // What all three have in common is white; the rest lies between two of them.
    const double white = std::min({c[0], c[1], c[2]});
    const int    first = c[0] >= 1.0 ? 0 : c[1] >= 1.0 ? 1 : 2, second = first == 0 ? (c[1] >= c[2] ? 1 : 2) : first == 1 ? (c[0] >= c[2] ? 0 : 2) : (c[0] >= c[1] ? 0 : 1);
    if (white > 0.88) return m.name = "white", m;
    const double share = (c[second] - white) / (1.0 - white);
    const Word*  w     = first == 0 ? (second == 1 ? kRedGreen : kRedBlue) : first == 1 ? (second == 0 ? kGreenRed : kGreenBlue) : (second == 0 ? kBlueRed : kBlueGreen);
    while (w->upTo < share) ++w;
    m.name = white > 0.33 ? std::string(w->tint) + " white" : white > 0.12 ? std::string("pale ") + w->name : w->name;
    return m;
}

}  // namespace ckt
