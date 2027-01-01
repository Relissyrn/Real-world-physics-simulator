// =============================================================================
//  circuit/units.hpp  -  numbers the way electronics writes them: 4.7k, 4k7, 100n
// =============================================================================
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace ckt {

// Units as they are shown (UTF-8).
constexpr const char* kOhm    = "\xCE\xA9";
constexpr const char* kDegree = "\xC2\xB0";
constexpr const char* kCelsius = "\xC2\xB0" "C";
constexpr const char* kMicro  = "\xC2\xB5";
constexpr const char* kMinus  = "\xE2\x88\x92";
constexpr const char* kPerRootHertz = "V/\xE2\x88\x9AHz";

// Units that take a prefix in front: 4.7 kΩ, but not 4.7 k%.
inline bool takesPrefix(const char* unit) {
    for (const char* u : {"V", "A", "W", "F", "H", "Hz", "s", "m", "S", "J", "T", "Wb", "C", "Ah", "B", "V/s", "rad/s", "N", "cd", kOhm, kPerRootHertz})
        if (std::strcmp(unit, u) == 0) return true;
    return false;
}

// Reads "4.7k", "4k7", "2M2", "100n", "10 uF", "1e-6", "3,3 V", "50 Hz"; "m" is a thousandth and "M" a million.
inline bool parseValue(const std::string& text, double& value) {
    std::string s;
    for (size_t k = 0; k < text.size(); ++k) {
        if (text.compare(k, 3, kMinus) == 0) s += '-', k += 2;  // (a real minus sign, as showValue() writes it)
        else if (text[k] != ' ' && text[k] != '\t') s += text[k] == ',' ? '.' : text[k];
    }
    if (s.empty()) return false;
    const bool numeric = std::strchr("+-.0123456789", s[0]) != nullptr;
    if (!numeric) return false;
    // (strtod would take "1e" and "0x" and "infinity" too: the number is measured by hand)
    size_t i = s[0] == '+' || s[0] == '-' ? 1 : 0, digits = 0;
    while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.')) digits += s[i] != '.', ++i;
    if (digits == 0) return false;
    size_t e = i;
    if (e < s.size() && (s[e] == 'e' || s[e] == 'E')) {
        ++e;
        if (e < s.size() && (s[e] == '+' || s[e] == '-')) ++e;
        const size_t from = e;
        while (e < s.size() && s[e] >= '0' && s[e] <= '9') ++e;
        if (e > from) i = e;
    }
    double      number = std::atof(s.substr(0, i).c_str());
    std::string rest   = s.substr(i);
    double      scale  = 1.0;
    size_t      used   = 0;
    if (!rest.empty()) {
        if (rest.compare(0, 2, kMicro) == 0 || rest.compare(0, 2, "\xCE\xBC") == 0) scale = 1e-6, used = 2;
        else if (rest.size() >= 3 && (rest[0] == 'm' || rest[0] == 'M') && (rest[1] == 'e' || rest[1] == 'E') && (rest[2] == 'g' || rest[2] == 'G')) scale = 1e6, used = 3;
        else {
            used = 1;
            switch (rest[0]) {
                case 'f': scale = 1e-15; break;
                case 'p': scale = 1e-12; break;
                case 'n': scale = 1e-9; break;
                case 'u': scale = 1e-6; break;
                case 'm': scale = 1e-3; break;
                case 'k': case 'K': scale = 1e3; break;
                case 'M': scale = 1e6; break;
                case 'G': scale = 1e9; break;
                case 'T': scale = 1e12; break;
                case 'R': case 'r': scale = 1.0; break;
                default: used = 0;
            }
            // "3.3 F" is 3.3 farads; "50 m" of cable would be 50 thousandths: whoever asks for metres writes no "m".
        }
        // Digits after the prefix are decimals: 4k7, 2M2, 1R5.
        if (used > 0 && s.find('.') == std::string::npos) {
            size_t      j = used;
            std::string decimals;
            while (j < rest.size() && rest[j] >= '0' && rest[j] <= '9') decimals += rest[j++];
            if (!decimals.empty()) {
                const double part = std::atof(("0." + decimals).c_str());
                number += (s[0] == '-' ? -part : part);
                used = j;
            }
        }
    }
    // What is left can only be a unit.
    for (size_t j = used; j < rest.size(); ++j)
        if (rest[j] >= '0' && rest[j] <= '9') return false;
    value = number * scale;
    return std::isfinite(value);
}

// "4.70 kΩ", "−12.0 mV", "330 Ω", "0 V": a few digits, and the prefix that suits them.
inline std::string showValue(double v, const char* unit, int digits = 3, bool trim = false) {
    static const char* const kPrefix[] = {"f", "p", "n", kMicro, "m", "", "k", "M", "G", "T"};
    if (std::isnan(v)) return std::string("? ") + unit;
    const bool glued = std::strcmp(unit, "%") == 0 || std::strcmp(unit, kDegree) == 0;
    double     a     = std::fabs(v);
    int        p     = 5;
    if (std::isinf(v)) return std::string(v < 0.0 ? kMinus : "") + "\xE2\x88\x9E " + unit;
    if (takesPrefix(unit) && a > 0.0) {
        while (p > 0 && a < 0.9995) a *= 1000.0, --p;
        while (p < 9 && a >= 999.5) a /= 1000.0, ++p;
        if (p == 0 && a < 0.9995) a = 0.0, p = 5;
    }
    int decimals = digits - 1;
    for (double m = 10.0; decimals > 0 && a >= m * (1.0 - 0.5 * std::pow(10.0, -digits)); m *= 10.0) --decimals;
    char b[64];
    if (a == 0.0) std::snprintf(b, sizeof b, "0");
    else std::snprintf(b, sizeof b, "%.*f", decimals, a);
    std::string s = b;
    if (v < 0.0 && s.find_first_of("123456789") != std::string::npos) s = kMinus + s;  // (no "-0.00")
    if (trim && s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    const std::string u = std::string(takesPrefix(unit) ? kPrefix[p] : "") + unit;
    if (u.empty()) return s;
    return s + (glued ? "" : " ") + u;
}

}  // namespace ckt
