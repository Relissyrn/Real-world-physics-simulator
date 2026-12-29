// =============================================================================
//  circuit/sketch.cpp  -  translates Arduino's C++ into the machine's instructions
// =============================================================================
//  C++ knows the type of everything beforehand, and so does this translator: an int
//  of an Uno has 16 bits and overflows at 32767, unsigned numbers begin again at 0,
//  7 / 2 is 3, and a byte is a byte. It reads the program twice: first for the names
//  of all functions (Arduino lets them be used before they are written) and for what
//  its classes contain, then for the contents of the functions.
//
//  #include <Adafruit_BME280.h> puts that library's header in front of the program: a
//  text in C++ too, which only says what there is. The objects of a class in it are
//  made by the library itself, which is written in Python (see Book in machine.hpp);
//  those of the program's own classes are objects of the same machine.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>

namespace ckt {
namespace {

struct Oops {
    int         line;
    std::string text;
};

// ---- Words -----------------------------------------------------------------------------------------------------------------
constexpr int kLongest = 2000000;  // an array: how many elements it can have (a neural network is an array of some 100,000 bytes)

enum class Tok { End, Name, Whole, Broken, Char, Text, Sign };
struct Token {
    Tok         kind;
    int         line;
    std::string text;
    long long   whole    = 0;
    double      broken   = 0.0;
    bool        isLong   = false, isUnsigned = false, based = false, isLongLong = false;
    const Book* book     = nullptr;  // the library in whose header it stands
};
struct Macro {
    bool                     takes = false, rest = false;  // its last name stands for all that are left: (what, ...)
    std::vector<std::string> names;
    std::vector<Token>       body;
    const Book*              book = nullptr;  // the library that defines it
};

bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

char escaped(const std::string& s, size_t& i) {  // after a backslash
    const char c = s[i++];
    switch (c) {
        case 'n': return '\n';
        case 't': return '\t';
        case 'r': return '\r';
        case '0': return '\0';
        case 'x': {
            const int v = static_cast<int>(std::strtol(s.substr(i, 2).c_str(), nullptr, 16));
            while (i < s.size() && std::isxdigit(static_cast<unsigned char>(s[i]))) ++i;
            return static_cast<char>(v);
        }
        default: return c;
    }
}

class Reader {  // text → words, with #define and the like carried out
public:
    explicit Reader(Machine& m) : m_(m) {
        const std::string board = m.pace.board;
        define("ARDUINO", 10819), define("F_CPU", m.pace.intBits == 16 ? 16000000 : board == "ESP32" ? 240000000 : 133000000);
        if (m.pace.extra > 0.0) define("BOARD_HAS_PSRAM");
        if (m.pace.intBits == 16) define("__AVR__"), define("__AVR_ATmega328P__"), define("ARDUINO_ARCH_AVR"), define("ARDUINO_AVR_" + board);
        else if (board == "ESP32") define("ESP32"), define("ARDUINO_ARCH_ESP32"), define("ARDUINO_ESP32_DEV");
        else define("ARDUINO_ARCH_RP2040"), define("PICO_RP2040"), define("ARDUINO_RASPBERRY_PI_PICO");
        // When the program was translated: every run begins at noon on 1 January 2026.
        macros_["__DATE__"].body = {{Tok::Text, 1, "Jan  1 2026"}};
        macros_["__TIME__"].body = {{Tok::Text, 1, "12:00:00"}};
        macros_["__FILE__"].body = {{Tok::Text, 1, "sketch.ino"}};
    }
    std::vector<Token> read(const std::string& s) {
        std::vector<Token> out, all;
        const int          last = divide(s, 1, nullptr, out);
        for (const auto& [name, text] : m_.files.all()) {  // the other parts of the sketch are translated along with it
            const size_t dot = name.rfind('.');
            if (dot == std::string::npos || includes.count(name)) continue;
            if (const std::string end = name.substr(dot); end == ".cpp" || end == ".c" || end == ".ino") divide(*text, m_.source(name) + 1, nullptr, out);
        }
        // What can be printed to belongs to Arduino.h; hardly any program mentions it.
        static const std::pair<const char*, std::set<std::string>> kQuiet[] = {
            {"HardwareSerial.h", {"HardwareSerial", "Serial1", "Serial2"}}, {"Stream.h", {"Stream", "Print"}},
            {"Esp.h", {"ESP", "hw_timer_t", "timerBegin", "TaskHandle_t", "xTaskCreate", "xTaskCreatePinnedToCore", "vTaskDelay", "vTaskDelete", "xTaskGetTickCount", "xPortGetCoreID", "portTICK_PERIOD_MS",
                       "portMUX_TYPE", "esp_timer_get_time", "temperatureRead", "touchRead", "esp_restart", "psramFound", "psramInit", "esp_err_t", "esp_err_to_name", "ESP_OK", "heap_caps_malloc",
                       "heap_caps_calloc", "heap_caps_get_free_size", "heap_caps_get_largest_free_block", "MALLOC_CAP_SPIRAM", "MALLOC_CAP_INTERNAL", "gpio_num_t"}},
            {"RP2040Support.h", {"rp2040", "analogReadTemp"}}};
        for (const auto& [header, names] : kQuiet) {
            if ((std::strcmp(header, "Esp.h") == 0 && !macros_.count("ESP32")) || (std::strcmp(header, "RP2040Support.h") == 0 && !macros_.count("PICO_RP2040"))) continue;
            const auto one = [&names = names](const Token& t) { return t.kind == Tok::Name && !t.book && names.count(t.text) != 0; };
            bool       any = std::any_of(out.begin(), out.end(), one);
            for (const auto& [name, macro] : macros_) any = any || (!macro.book && std::any_of(macro.body.begin(), macro.body.end(), one));  // (#define gpsPort Serial2)
            if (includes.count(header) || !any) continue;
            std::vector<Token> first;
            include(header, 1, first);
            const auto after = std::find_if(out.rbegin(), out.rend(), [](const Token& t) {  // (Stream extends what stands in the one, a serial port what stands in the other)
                return t.book && (std::strcmp(t.book->name, "Print.h") == 0 || std::strcmp(t.book->name, "Stream.h") == 0);
            });
            out.insert(after.base(), first.begin(), first.end());
        }
        expand(out, all, 0);
        all = flat(all);
        all.push_back({Tok::End, last, ""});
        return all;
    }
    std::set<std::string>    includes;
    std::vector<const Book*> books;  // in the order in which they are included

private:
    void define(const std::string& name, int value = 1) {
        Token t{Tok::Whole, 1, std::to_string(value)};
        t.whole = value;
        macros_[name].body = {t};
    }
    // A header (book) stands as a whole in the line that includes it.
    int divide(const std::string& s, int line, const Book* book, std::vector<Token>& out) {
        size_t            i     = 0;
        bool              fresh = true;
        std::vector<char> live;  // of each #if around: 0 not yet, 1 this part counts, 2 no other will
        const int         first = line;
        while (i < s.size()) {
            const char c = s[i];
            if (book) line = first;
            if (c == '\n') {
                ++line, ++i, fresh = true;
                continue;
            }
            if (c == ' ' || c == '\t' || c == '\r') {
                ++i;
                continue;
            }
            if (c == '#' && fresh) {
                std::string d;
                for (; i < s.size() && s[i] != '\n'; ++i) {
                    if (s[i] == '\\' && i + 1 < s.size() && (s[i + 1] == '\n' || s[i + 1] == '\r')) {
                        i += s[i + 1] == '\r' ? 2 : 1, ++line;
                        d += ' ';
                        continue;
                    }
                    if (s.compare(i, 2, "//") == 0) {
                        while (i < s.size() && s[i] != '\n') ++i;
                        break;
                    }
                    d += s[i];
                }
                directive(d, line, live, out, book);
                continue;
            }
            fresh = false;
            const size_t was = out.size();
            next(s, i, line, out);
            if (dead(live)) out.resize(was);
        }
        if (!live.empty()) throw Oops{line, "an #if or #ifdef is never closed: #endif is missing"};
        return line;
    }
    // Namespaces are taken away: what stands in them stands by itself, and names before a '::' that are theirs are left out. What only says where something
    // has to lie in the memory (alignas) goes as well. The templates of a library: with TfLite<1, 1, 2000> ml; the numbers are the first ones that its
    // constructor takes, and value<float>(0) is value_float(0).
    static std::vector<Token> flat(const std::vector<Token>& in) {
        const auto is      = [&in](size_t k, const char* s) { return k < in.size() && (in[k].kind == Tok::Sign || in[k].kind == Tok::Name) && in[k].text == s; };
        const auto named   = [&in](size_t k) { return k < in.size() && in[k].kind == Tok::Name; };
        const auto closing = [&](size_t k, const char* a, const char* b) {  // where the bracket ends that begins at k
            for (int open = 0; k < in.size(); ++k) {
                open += is(k, a) ? 1 : is(k, b) ? -1 : *b == '>' && is(k, ">>") ? -2 : 0;
                if (open <= 0) break;
            }
            return k;
        };
        std::set<std::string> spaces = {"std"}, templates, names;
        for (size_t i = 0; i < in.size(); ++i) {
            if (is(i, "namespace"))
                for (size_t k = i + 1; named(k); k += 2) spaces.insert(in[k].text);
            if (!in[i].book || in[i].kind != Tok::Name) continue;
            names.insert(in[i].text);
            if (const size_t k = is(i, "template") ? closing(i + 1, "<", ">") : 0; k && named(k + 2)) templates.insert(in[k + 2].text);
        }
        std::vector<Token> out;
        std::vector<char>  braces;  // of those that are open: does one belong to a namespace?
        for (size_t i = 0; i < in.size(); ++i) {
            if ((is(i, "using") && is(i + 1, "namespace")) || (is(i, "namespace") && is(i + 2, "="))) {
                while (i < in.size() && !is(i, ";")) ++i;
                continue;
            }
            if (is(i, "inline") && is(i + 1, "namespace")) continue;
            if (is(i, "namespace")) {
                while (i + 1 < in.size() && !is(i, "{") && !is(i + 1, ";")) ++i;
                braces.push_back(1);
                continue;
            }
            if (is(i, "{")) braces.push_back(0);
            if (is(i, "}") && !braces.empty()) {
                const char gone = braces.back();
                braces.pop_back();
                if (gone) continue;
            }
            if ((is(i, "alignas") || is(i, "__attribute__") || is(i, "__aligned")) && is(i + 1, "(")) {
                i = closing(i + 1, "(", ")");
                continue;
            }
            if (named(i) && spaces.count(in[i].text) && is(i + 1, "::") && !(i && (is(i - 1, ".") || is(i - 1, "->")))) {
                ++i;
                continue;
            }
            if (is(i, "::") && named(i + 1) && spaces.count(in[i + 1].text) && is(i + 2, "::")) continue;
            if (in[i].book && is(i, "template")) {
                i = closing(i + 1, "<", ">");
                continue;
            }
            if (named(i) && is(i + 1, "<") && named(i + 2) && is(i + 3, ">") && is(i + 4, "(") && names.count(in[i].text + "_" + in[i + 2].text)) {
                out.push_back(in[i]);
                out.back().text += "_" + in[i + 2].text, i += 3;
                continue;
            }
            out.push_back(in[i]);
            if (!named(i) || !templates.count(in[i].text) || !is(i + 1, "<")) continue;
            const size_t             end = closing(i + 1, "<", ">");
            const std::vector<Token> all(in.begin() + static_cast<std::ptrdiff_t>(std::min(i + 2, in.size())), in.begin() + static_cast<std::ptrdiff_t>(std::min(std::max(end, i + 2), in.size())));
            const std::vector<Token> args = flat(all);
            const Token              sign{Tok::Sign, in[i].line, ""};
            i = end;
            if (named(i + 1)) out.push_back(in[++i]);  // (the name of the object)
            else if (!is(i + 1, "(")) continue;        // (a pointer: nothing is made)
            out.push_back(sign), out.back().text = "(";
            out.insert(out.end(), args.begin(), args.end());
            const bool more = is(i + 1, "(") || is(i + 1, "{");
            if (more && !is(i + 2, ")") && !is(i + 2, "}")) out.push_back(sign), out.back().text = ",";
            else if (!more) out.push_back(sign), out.back().text = ")";
            if (more) ++i;  // (its own bracket goes on)
        }
        return out;
    }
    static bool dead(const std::vector<char>& live) { return std::any_of(live.begin(), live.end(), [](char k) { return k != 1; }); }
    void directive(const std::string& d, int line, std::vector<char>& live, std::vector<Token>& out, const Book* book) {
        size_t i = 1;
        auto   word = [&] {
            while (i < d.size() && (d[i] == ' ' || d[i] == '\t')) ++i;
            std::string w;
            while (i < d.size() && (isLetter(d[i]) || isDigit(d[i]))) w += d[i++];
            return w;
        };
        const std::string what = word();
        const bool        none = dead(live);
        if (what == "ifdef" || what == "ifndef" || what == "if") {
            live.push_back(none ? 2 : (what == "if" ? holds(d.substr(i), line) : (macros_.count(word()) > 0) == (what == "ifdef")) ? 1 : 0);
            return;
        }
        if (what == "else" || what == "endif" || what == "elif") {
            if (live.empty()) throw Oops{line, "#" + what + " without #if"};
            char& now = live.back();
            if (what == "endif") live.pop_back();
            else if (now != 0) now = 2;
            else if (what == "else" || holds(d.substr(i), line)) now = 1;
            return;
        }
        if (none) return;
        if (what == "include") {
            const size_t a = d.find_first_of("<\""), b = d.find_first_of(">\"", a + 1);
            if (a == std::string::npos || b == std::string::npos) throw Oops{line, "the name of the library is missing: #include <Servo.h>"};
            include(d.substr(a + 1, b - a - 1), line, out);
        } else if (what == "define") {
            const std::string name = word();
            Macro             m;
            if (i < d.size() && d[i] == '(') {
                m.takes = true;
                ++i;
                while (true) {
                    const std::string p = word();
                    if (!p.empty()) m.names.push_back(p);
                    if (d.compare(std::min(i, d.size()), 3, "...") == 0) i += 3, m.rest = true, m.names.push_back("__VA_ARGS__");
                    while (i < d.size() && d[i] == ' ') ++i;
                    if (i < d.size() && d[i++] == ',') continue;
                    break;
                }
            }
            m.body = words(d.substr(std::min(i, d.size())), line);
            if (!m.body.empty() && m.body.back().kind == Tok::Sign && m.body.back().text == ";") throw Oops{line, "a #define does not end with a ';' (it would be put in wherever " + name + " stands)"};
            m.book = book;
            macros_[name] = m;
        } else if (what == "undef") {
            macros_.erase(word());
        } else if (what == "error") {
            throw Oops{line, "#error" + d.substr(i)};
        } else if (what != "pragma" && what != "warning" && !what.empty()) {
            throw Oops{line, "#" + what + " is not supported here"};
        }
    }
    std::vector<Token> words(const std::string& d, int line) {
        std::vector<Token> all;
        for (size_t i = 0; i < d.size();) {
            if (d[i] == ' ' || d[i] == '\t' || d[i] == '\r') ++i;
            else next(d, i, line, all);
        }
        return all;
    }
    void include(const std::string& name, int line, std::vector<Token>& out) {
        static const std::set<std::string> kPlain = {"Arduino.h", "Servo.h", "ESP32Servo.h", "math.h", "stdint.h", "stdlib.h", "string.h", "stdio.h", "stdbool.h", "stddef.h", "inttypes.h", "ctype.h",
                                                     "avr/pgmspace.h", "pgmspace.h", "avr/interrupt.h", "util/delay.h", "avr/power.h", "avr/io.h", "avr/wdt.h", "limits.h", "float.h", "assert.h",
                                                     "cmath", "cstdint", "cstdlib", "cstring", "climits", "cfloat", "algorithm", "esp_system.h", "esp_random.h", "esp_timer.h", "esp32-hal-ledc.h",
                                                     "esp32-hal-timer.h", "esp32-hal-psram.h", "esp32-hal-cam.h", "esp_heap_caps.h", "driver/gpio.h", "driver/rtc_io.h", "freertos/FreeRTOS.h", "freertos/task.h", "driver/ledc.h", "pico/stdlib.h"};
        if (!includes.insert(name).second || kPlain.count(name)) return;
        if (const std::string* own = m_.files.find(name)) return void(divide(*own, m_.source(name) + 1, nullptr, out));
        if (name.rfind("tensorflow/lite/", 0) == 0) return include("TensorFlowLite.h", line, out);  // (it is all in one here)
        std::string near_;
        const bool  avr = macros_.count("__AVR__") != 0;
        if ((name == "TimerOne.h" || name == "MsTimer2.h") && !avr)
            throw Oops{line, name + " is made for the Arduino Uno and Nano: " + (macros_.count("ESP32") ? "an ESP32 has Ticker.h and timerBegin()" : "here loop() has to look at millis()")};
        if (avr && name.find("TensorF") != std::string::npos)
            throw Oops{line, "TensorFlow Lite needs a processor with 32 bits and more memory (an ESP32, a Pico). For " + std::string(macros_.count("ARDUINO_AVR_NANO") ? "a Nano" : "an Uno") + " a small network can be written down as arrays: the weights, and loops that multiply and add up"};
        if (name == "esp_camera.h" && !macros_.count("BOARD_HAS_PSRAM")) throw Oops{line, "this board has no camera: esp_camera.h is for the ESP32-CAM"};
        const bool card = (name == "SD.h" || name == "SD_MMC.h") && !macros_.count("BOARD_HAS_PSRAM"), flash = name == "LittleFS.h" || name == "FS.h" || name == "SPIFFS.h" || name == "Preferences.h";
        if (flash && (avr || (macros_.count("PICO_RP2040") && name[0] != 'L' && name[0] != 'F'))) throw Oops{line, avr ? "this board has no files: EEPROM.h keeps up to 1024 bytes" : "this belongs to the ESP32: LittleFS.h keeps files on a Pico"};
        if (name == "Ticker.h" && !macros_.count("ESP32")) throw Oops{line, std::string("Ticker.h is made for the ESP32: ") + (avr ? "TimerOne.h or MsTimer2.h does it here" : "here loop() has to look at millis()")};
        for (const Book* b : sketchBooks()) {
            if (name == b->name && !card) {
                std::vector<Token> all;
                divide(b->header, line, b, all);
                for (Token& t : all) t.book = t.book ? t.book : b;  // (what the program defines does not touch it)
                out.insert(out.end(), all.begin(), all.end());
                books.push_back(b);
                return;
            }
            const std::string is = b->name;
            if (is.size() == name.size() && std::equal(is.begin(), is.end(), name.begin(), [](char p, char q) { return (p | 32) == (q | 32); })) near_ = is;
        }
        // Libraries that others stand in for
        static const std::pair<const char*, const char*> kInstead[] = {{"FastLED.h", "Adafruit_NeoPixel.h drives the same lights"}, {"MD_MAXPanel.h", "MD_Parola.h writes on the same displays"},
                                                                       {"TFT_eSPI.h", "Adafruit_ST7735.h drives the same display"}, {"U8g2lib.h", "Adafruit_SSD1306.h drives the same display"},
                                                                       {"U8x8lib.h", "Adafruit_SSD1306.h drives the same display"}, {"DHTesp.h", "DHT.h reads the same sensor"},
                                                                       {"SimpleDHT.h", "DHT.h reads the same sensor"}, {"dht.h", "DHT.h (in capital letters) reads the same sensor"},
                                                                       {"WiFi.h", "there is no radio in this circuit"}, {"ESP8266WiFi.h", "there is no radio in this circuit"}, {"SD.h", "there is no memory card in this circuit (an ESP32-CAM has one)"},
                                                                       {"SD_MMC.h", "there is no memory card in this circuit (an ESP32-CAM has one)"}, {"SdFat.h", "SD_MMC.h writes on the ESP32-CAM's card"}};
        for (const auto& [given, words] : kInstead)
            if (name == given) throw Oops{line, "the library " + name + " is not simulated here: " + words};
        throw Oops{line, near_.empty() ? "the library " + name + " is not simulated here" + (avr ? ". Choose \"Machine code\" above the program: then the Arduino IDE's compiler takes the libraries that you have installed" : "")
                                       : "'" + name + "' is not known; '" + near_ + "' is (capital letters count)"};
    }
    // What stands behind #if.
    bool holds(const std::string& d, int line) {
        std::vector<Token> in = words(d, line), all, out;
        for (size_t k = 0; k < in.size(); ++k) {  // defined(NAME)
            if (in[k].text != "defined") {
                all.push_back(in[k]);
                continue;
            }
            const bool open = k + 1 < in.size() && in[k + 1].text == "(";
            k += open ? 2 : 1;
            Token t{Tok::Whole, line, ""};
            t.whole = k < in.size() && macros_.count(in[k].text) > 0;
            all.push_back(t);
            k += open;
        }
        expand(all, out, 0);
        out.push_back({Tok::End, line, ""});
        size_t          at = 0;
        const long long v  = reckon(out, at, 0);
        if (out[at].kind != Tok::End) throw Oops{line, "this #if cannot be worked out: '" + out[at].text + "'"};
        return v != 0;
    }
    static long long reckon(const std::vector<Token>& t, size_t& i, int least) {
        static const char* const kLevels[][5] = {{"||"}, {"&&"}, {"==", "!="}, {"<=", ">=", "<", ">"}, {"+", "-"}, {"*", "/", "%"}};
        const auto sign = [&](const char* s) { return t[i].kind == Tok::Sign && t[i].text == s; };
        if (least == 6) {
            if (sign("!")) return ++i, !reckon(t, i, 6);
            if (sign("-")) return ++i, -reckon(t, i, 6);
            if (sign("(")) {
                const long long v = reckon(t, ++i, 0);
                if (!sign(")")) throw Oops{t[i].line, "a ')' is missing in this #if"};
                return ++i, v;
            }
            if (t[i].kind == Tok::Whole || t[i].kind == Tok::Char) return t[i++].whole;
            if (t[i].kind == Tok::Name) return ++i, 0;  // (what is not defined counts as 0)
            throw Oops{t[i].line, "this #if is not finished"};
        }
        long long a = reckon(t, i, least + 1);
        for (;;) {
            const char* op = nullptr;
            for (const char* s : kLevels[least])
                if (s && !op && sign(s)) op = s;
            if (!op) return a;
            const std::string o = op;
            const long long   b = reckon(t, ++i, least + 1);
            if ((o == "/" || o == "%") && b == 0) throw Oops{t[i].line, "division by zero"};
            a = o == "||" ? (a || b) : o == "&&" ? (a && b) : o == "==" ? a == b : o == "!=" ? a != b : o == "<=" ? a <= b : o == ">=" ? a >= b : o == "<" ? a < b : o == ">" ? a > b :
                o == "+" ? a + b : o == "-" ? a - b : o == "*" ? a * b : o == "/" ? a / b : a % b;
        }
    }
    void next(const std::string& s, size_t& i, int& line, std::vector<Token>& out) {
        const char c  = s[i];
        auto       at = [&s](size_t k) { return k < s.size() ? s[k] : '\0'; };
        if (s.compare(i, 2, "//") == 0) {
            while (i < s.size() && s[i] != '\n') ++i;
            return;
        }
        if (s.compare(i, 2, "/*") == 0) {
            const int from = line;
            for (i += 2; i < s.size() && s.compare(i, 2, "*/") != 0; ++i) line += s[i] == '\n';
            if (i >= s.size()) throw Oops{from, "this comment has no end: */ is missing"};
            i += 2;
            return;
        }
        if (c == '"') {
            Token t{Tok::Text, line, ""};
            for (++i;;) {
                if (i >= s.size() || s[i] == '\n') throw Oops{line, "this text has no closing quote"};
                if (s[i] == '"') break;
                if (s[i] == '\\' && i + 1 < s.size()) ++i, t.text += escaped(s, i);
                else t.text += s[i++];
            }
            ++i;
            if (!out.empty() && out.back().kind == Tok::Text) out.back().text += t.text;  // "a" "b" is one
            else out.push_back(t);
            return;
        }
        if (c == '\'') {
            Token t{Tok::Char, line, ""};
            ++i;
            if (at(i) == '\\') ++i, t.whole = escaped(s, i);
            else t.whole = at(i++);
            if (at(i) != '\'') throw Oops{line, "single quotes hold one character; a text has \"double\" quotes"};
            ++i;
            out.push_back(t);
            return;
        }
        if (isDigit(c) || (c == '.' && isDigit(at(i + 1)))) {
            Token  t{Tok::Whole, line, ""};
            size_t j = i;
            if (c == '0' && (at(i + 1) | 32) == 'x') {
                for (j += 2; std::isxdigit(static_cast<unsigned char>(at(j)));) t.text += s[j++];
                t.whole = static_cast<long long>(std::strtoull(t.text.c_str(), nullptr, 16)), t.based = true;
            } else if (c == '0' && (at(i + 1) | 32) == 'b') {
                for (j += 2; at(j) == '0' || at(j) == '1';) t.text += s[j++];
                t.whole = static_cast<long long>(std::strtoull(t.text.c_str(), nullptr, 2)), t.based = true;
            } else {
                while (isDigit(at(j)) || at(j) == '.' || (at(j) | 32) == 'e' || ((at(j) == '+' || at(j) == '-') && (at(j - 1) | 32) == 'e')) {
                    if (s[j] == '.' || (s[j] | 32) == 'e') t.kind = Tok::Broken;
                    t.text += s[j++];
                }
                if (t.kind == Tok::Broken) t.broken = std::strtod(t.text.c_str(), nullptr);
                else t.based = t.text.size() > 1 && t.text[0] == '0', t.whole = static_cast<long long>(std::strtoull(t.text.c_str(), nullptr, t.based ? 8 : 10));
            }
            while (isLetter(at(j))) {
                const char k = static_cast<char>(at(j) | 32);
                if (k == 'u') t.isUnsigned = true;
                else if (k == 'l') t.isLongLong = t.isLong, t.isLong = true;
                else if (k == 'f' && t.kind == Tok::Broken) t.isLong = true;
                else throw Oops{line, "this is neither a number nor a name: " + s.substr(i, j - i + 1)};
                ++j;
            }
            i = j;
            out.push_back(t);
            return;
        }
        if (isLetter(c)) {
            Token t{Tok::Name, line, ""};
            while (isLetter(at(i)) || isDigit(at(i))) t.text += s[i++];
            out.push_back(t);
            return;
        }
        if (c & 0x80) throw Oops{line, s.compare(i, 2, "\xE2\x80") == 0 ? "use the plain quotes ' and \" (these ones were made for books)" : "this character has no meaning in a program (outside of a text)"};
        static const char* const kSigns[] = {"...", "##", "<<=", ">>=", "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "++", "--", "::", "->",
                                             "+", "-", "*", "/", "%", "&", "|", "^", "~", "!", "<", ">", "(", ")", "[", "]", "{", "}", ",", ":", ".", ";", "=", "?"};
        for (const char* k : kSigns) {
            if (s.compare(i, std::strlen(k), k) != 0) continue;
            out.push_back({Tok::Sign, line, k});
            i += std::strlen(k);
            return;
        }
        throw Oops{line, std::string("this sign has no meaning here: ") + c};
    }
    void expand(const std::vector<Token>& in, std::vector<Token>& out, int depth) {
        if (depth > 40) throw Oops{in.empty() ? 1 : in[0].line, "a #define uses itself"};
        if ((expanded_ += in.size() + 1) > 1000000) throw Oops{in.empty() ? 1 : in[0].line, "the #defines make this program too long"};
        for (size_t i = 0; i < in.size(); ++i) {
            const auto it = in[i].kind == Tok::Name ? macros_.find(in[i].text) : macros_.end();
            if (in[i].kind == Tok::Name && in[i].text == "__LINE__") {
                Token t{Tok::Whole, in[i].line, std::to_string(in[i].line)};
                t.whole = in[i].line;
                out.push_back(t);
                continue;
            }
            if (it == macros_.end() || (in[i].book && !it->second.book) || (it->second.takes && !(i + 1 < in.size() && in[i + 1].text == "(" && in[i + 1].kind == Tok::Sign))) {
                if (in[i].kind == Tok::Text && !out.empty() && out.back().kind == Tok::Text) out.back().text += in[i].text;
                else out.push_back(in[i]);
                continue;
            }
            const Macro&                    m    = it->second;
            const int                       line = in[i].line;
            std::vector<std::vector<Token>> args(1);
            if (m.takes) {
                int open = 1;
                for (i += 2; i < in.size(); ++i) {
                    const std::string& t = in[i].kind == Tok::Sign ? in[i].text : "";
                    if (t == "(") ++open;
                    if (t == ")" && --open == 0) break;
                    if (t == "," && open == 1 && !(m.rest && args.size() == m.names.size())) args.emplace_back();
                    else args.back().push_back(in[i]);
                }
            }
            std::vector<Token> body;
            for (const Token& t : m.body) {
                const auto p = t.kind == Tok::Name ? std::find(m.names.begin(), m.names.end(), t.text) : m.names.end();
                if (t.kind == Tok::Sign && t.text == "##") continue;  // (, ##__VA_ARGS__)
                if (m.rest && p != m.names.end() && p + 1 == m.names.end() && (args.size() < m.names.size() || args.back().empty()) && !body.empty() && body.back().text == ",") body.pop_back();
                if (p == m.names.end()) body.push_back(t);
                else if (static_cast<size_t>(p - m.names.begin()) < args.size()) {
                    const auto& a = args[static_cast<size_t>(p - m.names.begin())];
                    body.insert(body.end(), a.begin(), a.end());
                }
            }
            for (Token& t : body) t.line = line;
            expand(body, out, depth + 1);
        }
    }
    Machine&                     m_;
    std::map<std::string, Macro> macros_;
    size_t                       expanded_ = 0;
};

// ---- Types --------------------------------------------------------------------------------------------------------------------------
struct Shape;
struct Type {
    CType                 base = cVoid;
    std::vector<int>      dims;               // of an array; -1: as long as what it is given
    bool                  fixed   = false;    // const
    bool                  pointer = false;    // to an object
    bool                  ref     = false;    // '&': whoever gets it may change what it was given
    const Shape*          cls     = nullptr;  // of cThing: the class
    std::shared_ptr<Type> gives;              // of cCall, a pointer to a function
    std::shared_ptr<std::vector<Type>> takes;
    bool array() const { return !dims.empty(); }
    bool number() const { return dims.empty() && base >= cBool && base <= cF64; }
    bool broken() const { return dims.empty() && (base == cF32 || base == cF64); }
    bool whole() const { return number() && !broken(); }
    bool text() const { return dims.empty() && (base == cString || base == cChars); }
    bool chars() const { return dims.size() == 1 && (base == cSChar || base == cUChar); }  // char name[20]
    bool thing() const { return dims.empty() && base == cThing; }
    bool held() const { return dims.empty() && (base == cThing || base == cServo || base == cSerial); }  // an object of the machine: whoever is given it has the same one
};
int  bytesOf(CType t) { return t <= cU8 ? 1 : t <= cU16 ? 2 : t <= cU32 || t == cF32 ? 4 : 8; }
bool isCharacter(CType t) { return t == cSChar || t == cUChar; }
bool isUnsigned(CType t) { return t == cUChar || t == cU8 || t == cU16 || t == cU32 || t == cU64 || t == cBool; }
const char* nameOf(CType t) {
    static const char* const k[] = {"void", "bool", "char", "char", "int8_t", "byte", "int", "unsigned int", "long", "unsigned long", "long long", "unsigned long long", "float", "double", "String", "char text", "Servo", "Serial", "an array", "an object", "a function"};
    return k[t];
}

// ---- The tree of an expression ----------------------------------------------------------------------------------------------------------
// Field: a member of an object. Make: a new object. Refer: a variable that a function may change: it gets a box with its value in it, and what is in
// the box afterwards goes back into the variable. Same: two pointers. Invoke: calls what a pointer to a function leads to. Row: a new array.
// Braced: { ... } as an argument, which is read when it is known what the function takes.
enum class Is { Const, Local, Global, Function, Cast, Arith, Order, And, Or, Not, Choose, Assign, Change, Step, Element, Native, Call, Method, Comma, Field, Make, Refer, Same, Invoke, Row, Braced };
struct Node;
using Ptr = std::unique_ptr<Node>;
struct Node {
    Is               is;
    int              line;
    Type             type;
    int              a = 0;      // a slot, a name, an operator, a function; of Row: how many elements; of Refer: the first of four slots; of Comma: 1 if
                                 // the first value counts
    int              b = 0;      // of Change: the type that it is reckoned in; of Step: 1 up, -1 down; of Element: 1 what is in a box; of Make: its
                                 // constructor; of Field: 1 in an object of a library
    bool             before = false;  // of Step: ++x; of Make: { ... }, one value for each member; of Refer: &name[i], the array from there on
    bool             plain  = false;  // of a constant: a number that was written down
    Value            value;
    NativeFn         fn = nullptr;
    std::string      name;
    std::vector<Ptr> kids;
    int              height = 1;  // how far its end is below it
};
// (A row such as a + b + c ... grows with every link, though nothing in it is nested.)
Ptr measured(Ptr n) {
    for (const Ptr& k : n->kids) n->height = std::max(n->height, k->height + 1);
    if (n->height > 300) throw Oops{n->line, "this expression is too long: divide it into several lines"};
    return n;
}
Ptr copy(const Node& n) {
    Ptr c(new Node{n.is, n.line, n.type, n.a, n.b, n.before, n.plain, n.value, n.fn, n.name, {}, n.height});
    for (const Ptr& k : n.kids) c->kids.push_back(copy(*k));
    return c;
}

// As long as it is there, the text is one level deeper. What reads and translates a program goes down with it, level by level,
// and has to come up again before its stack ends.
struct Level {
    int& n;
    Level(int& depth, int most, int line) : n(depth) {
        if (++n > most) throw Oops{line, "this is nested too deeply"};
    }
    ~Level() { --n; }
    Level(const Level&) = delete;
    Level& operator=(const Level&) = delete;
};

struct Symbol {
    enum Where { Local, Global, Constant, Alias } where = Local;
    Type                  type;
    int                   at = 0;
    Value                 value;
    std::shared_ptr<Node> as;  // Alias: another name for this
};
// A class or a struct.
struct Shape {
    struct Field {
        std::string name;
        Type        type;
        size_t      value  = 0;         // where the value begins that it gets first; 0: none is written
        bool        hidden = false;     // private
        int         id     = 0, line = 0;  // its name in the machine
    };
    std::string                   name;
    const Shape*                  base    = nullptr;  // which it extends
    const Book*                   book    = nullptr;  // the library whose it is
    bool                          foreign = false;    // and that makes its objects itself
    bool                          whole   = false;    // what it contains has been read, not only its name
    int                           line    = 0;
    std::vector<Field>            fields;
    std::map<std::string, Symbol> names;              // its constants, and what all its objects share
    Value                         made;               // the machine's class
    bool extends(const Shape* of) const {
        for (const Shape* s = this; s; s = s->base)
            if (s == of) return true;
        return false;
    }
    const Field* field(const std::string& n) const {
        for (const Shape* s = this; s; s = s->base)
            for (const Field& f : s->fields)
                if (f.name == n) return &f;
        return nullptr;
    }
    const Symbol* named(const std::string& n) const {
        for (const Shape* s = this; s; s = s->base)
            if (const auto it = s->names.find(n); it != s->names.end()) return &it->second;
        return nullptr;
    }
};
std::string nameOf(const Type& t) { return (t.array() ? "an array of " : "") + (t.cls ? t.cls->name : std::string(nameOf(t.base))) + (t.pointer ? "*" : ""); }

struct Function {
    std::string              name;
    Type                     gives;
    std::vector<Type>        takes;
    std::vector<std::string> names;
    std::vector<Ptr>         otherwise;  // the values of parameters that may be left out
    int                      code = 0, line = 0;
    const Shape*             cls  = nullptr;  // of a method: whose
    bool                     makes = false, still = false, dynamic = false, hidden = false;  // a constructor; static; virtual; private
    bool                     shows = false, pure = false;                                    // it takes whatever can be printed (...); = 0
    bool                     itself = false;  // a constructor that nobody has written
    int                      raw    = 0;      // of a library: its last argument can be anything, of which it sees the bytes: 1 it keeps them, 2 it gives them
    size_t                   from = 0, init = 0;  // where its contents begin, and what stands behind the ':' of a constructor
    int                      as   = 0;        // the name by which the machine finds it: one of a library, or a virtual one
    const Book*              book = nullptr;  // the library whose it is (one that belongs to no class)
};
bool alike(const Type& a, const Type& b) { return a.base == b.base && a.dims.size() == b.dims.size() && a.cls == b.cls && a.pointer == b.pointer; }
bool alike(const Function& a, const Function& b) {
    return a.name == b.name && a.cls == b.cls && std::equal(a.takes.begin(), a.takes.end(), b.takes.begin(), b.takes.end(), [](const Type& x, const Type& y) { return alike(x, y); });
}

// ---- Functions that are written here --------------------------------------------------------------------------------------------------------
const std::string& text(const Value& v) { return static_cast<Str*>(v.o)->s; }
template <class F>
Did mathOf(Call& c, F f) {
    const double x = c.pos[0].real(), y = c.n > 1 ? c.pos[1].real() : 0.0;
    c.f.clock += c.m.pace.intBits == 16 ? 8e-5 : 1e-6;  // (an Uno has to work such things out by hand)
    return c.give(Value::of(static_cast<double>(f(x, y))));
}
#define CKT_MATH(name, expression) {name, [](Call& c) { return mathOf(c, [](double x, double y) { return (void)x, (void)y, (expression); }); }}
struct Named {
    const char* name;
    NativeFn    fn;
};
const Named kMathOne[] = {CKT_MATH("sin", std::sin(x)), CKT_MATH("cos", std::cos(x)), CKT_MATH("tan", std::tan(x)), CKT_MATH("asin", std::asin(x)), CKT_MATH("acos", std::acos(x)),
                          CKT_MATH("atan", std::atan(x)), CKT_MATH("sqrt", std::sqrt(x)), CKT_MATH("exp", std::exp(x)), CKT_MATH("log", std::log(x)), CKT_MATH("log10", std::log10(x)),
                          CKT_MATH("fabs", std::fabs(x)), CKT_MATH("floor", std::floor(x)), CKT_MATH("ceil", std::ceil(x)), CKT_MATH("trunc", std::trunc(x)), CKT_MATH("radians", x * 0.017453292519943295),
                          CKT_MATH("degrees", x * 57.29577951308232), CKT_MATH("sinh", std::sinh(x)), CKT_MATH("cosh", std::cosh(x)), CKT_MATH("tanh", std::tanh(x)), CKT_MATH("cbrt", std::cbrt(x)),
                          CKT_MATH("square", x * x), CKT_MATH("log2", std::log2(x)), CKT_MATH("exp2", std::exp2(x))};
const Named kMathTwo[] = {CKT_MATH("pow", std::pow(x, y)), CKT_MATH("atan2", std::atan2(x, y)), CKT_MATH("fmod", std::fmod(x, y)), CKT_MATH("hypot", std::hypot(x, y)), CKT_MATH("fmin", std::fmin(x, y)),
                          CKT_MATH("fmax", std::fmax(x, y)), CKT_MATH("copysign", std::copysign(x, y)), CKT_MATH("fdim", std::fdim(x, y))};
#undef CKT_MATH
Did nRoundOff(Call& c) { return c.give(Value::of(std::round(c.pos[0].real()))); }
Did nRound(Call& c) { return c.give(Value::of(static_cast<long long>(std::floor(std::fabs(c.pos[0].real()) + 0.5)) * (c.pos[0].real() < 0.0 ? -1 : 1))); }
Did nIsnan(Call& c) { return c.give(Value::of(std::isnan(c.pos[0].real()) ? 1 : 0)); }
Did nIsinf(Call& c) { return c.give(Value::of(!std::isinf(c.pos[0].real()) ? 0 : c.m.pace.intBits == 16 && c.pos[0].real() < 0.0 ? -1 : 1)); }
Did nIsfinite(Call& c) { return c.give(Value::of(std::isfinite(c.pos[0].real()) ? 1 : 0)); }
Did nSignbit(Call& c) { return c.give(Value::of(std::signbit(c.pos[0].real()) ? 1 : 0)); }
Did nLdexp(Call& c) { return c.give(Value::of(std::ldexp(c.pos[0].real(), static_cast<int>(std::clamp(c.pos[1].i, -5000ll, 5000ll))))); }
long long wholeOf(double x) { return std::isnan(x) || std::fabs(x) > 2147483647.0 ? -2147483648ll : static_cast<long long>(x); }
Did nWhole(Call& c) { return c.give(Value::of(wholeOf(std::round(c.pos[0].real())))); }  // lround()
Did nEven(Call& c) {  // lrint(): a half goes to the even number
    const double x = c.pos[0].real(), down = std::floor(x), rest = x - down;
    return c.give(Value::of(wholeOf(rest < 0.5 || (rest == 0.5 && std::fmod(down, 2.0) == 0.0) ? down : down + 1.0)));
}
Did nAbs(Call& c) { return c.give(c.pos[0].t == Value::tFloat ? Value::of(std::fabs(c.pos[0].f)) : Value::of(c.pos[0].i < 0 ? -c.pos[0].i : c.pos[0].i)); }
Did nMin(Call& c) { return c.give(c.pos[1].real() < c.pos[0].real() ? c.pos[1] : c.pos[0]); }
Did nMax(Call& c) { return c.give(c.pos[1].real() > c.pos[0].real() ? c.pos[1] : c.pos[0]); }
Did nConstrain(Call& c) { return c.give(c.pos[0].real() < c.pos[1].real() ? c.pos[1] : c.pos[0].real() > c.pos[2].real() ? c.pos[2] : c.pos[0]); }
Did nMap(Call& c) {
    const long long x = c.pos[0].i, a = c.pos[1].i, b = c.pos[2].i, p = c.pos[3].i, q = c.pos[4].i;
    if (a == b) return c.raise("ZeroDivisionError", "map(): the range that it comes from is empty: division by zero");
    c.f.clock += c.m.pace.intBits == 16 ? 4e-5 : 1e-6;
    return c.give(Value::of(static_cast<long long>(static_cast<std::int32_t>((x - a) * (q - p))) / (b - a) + p));  // (long numbers: too large ones overflow)
}
Did nBit(Call& c) { return c.give(Value::of(static_cast<long long>(c.pos[0].i >> (c.pos[1].i & 63) & 1))); }
// Objects. An object of its own with the same contents; plan says what belongs to it, in pairs: a member's name and that member's own plan
// (0: numbers or texts). Whatever else it knows of, both know.
Value twin(Machine& m, const Value& v, const Value& plan) {
    if (v.is(Sort::List)) {
        std::vector<Value> all;
        for (const Value& x : static_cast<List*>(v.o)->v) all.push_back(twin(m, x, plan));
        const Value l = m.list(std::move(all));
        static_cast<List*>(l.o)->fixed = true;
        return l;
    }
    if (!v.is(Sort::Instance) || !plan.is(Sort::Tuple)) return v;
    Instance*   x    = m.make<Instance>();
    const Value held = Value::of(static_cast<Object*>(x));
    m.hold(v.o->bytes());
    x->cls = static_cast<Instance*>(v.o)->cls, x->attrs = static_cast<Instance*>(v.o)->attrs;
    for (const Value& one : static_cast<List*>(plan.o)->v) {
        const std::vector<Value>& pair = static_cast<List*>(one.o)->v;
        for (auto& [k, w] : x->attrs)
            if (k == pair[0].i) w = twin(m, w, pair[1]);
    }
    return held;
}
Did nObject(Call& c) {
    Instance*   x    = c.m.make<Instance>();
    const Value held = Value::of(static_cast<Object*>(x));
    x->cls = c.pos[0];
    return c.give(held);
}
Did nCopy(Call& c) {  // object or array, plan, and its class (one that this one extends gets only what is its own)
    const Value v = twin(c.m, c.pos[0], c.pos[1]);
    if (c.n > 2 && v.is(Sort::Instance)) static_cast<Instance*>(v.o)->cls = c.pos[2];
    return c.give(v);
}
Did nInto(Call& c) {  // object, another one whose contents it gets, plan
    if (!c.pos[0].is(Sort::Instance) || !c.pos[1].is(Sort::Instance)) return c.raise("TypeError", "this pointer leads nowhere (nullptr): a real board would crash");
    if (c.pos[0].o != c.pos[1].o) {
        const Value x  = twin(c.m, c.pos[1], c.pos[2]);
        auto&       to = static_cast<Instance*>(c.pos[0].o)->attrs;
        for (const auto& [k, v] : static_cast<Instance*>(x.o)->attrs) {
            const int  id = k;
            const auto it = std::find_if(to.begin(), to.end(), [id](const auto& a) { return a.first == id; });
            if (it != to.end()) it->second = v;
        }
    }
    return c.give(c.pos[0]);
}
Did nRepeat(Call& c) {  // object, how many, plan
    std::vector<Value> all{c.pos[0]};
    c.m.toil(static_cast<size_t>(c.pos[1].i) * 64);
    while (static_cast<long long>(all.size()) < c.pos[1].i) all.push_back(twin(c.m, c.pos[0], c.pos[2]));
    const Value l = c.m.list(std::move(all));
    static_cast<List*>(l.o)->fixed = true;
    return c.give(l);
}
// &name[i]: a function gets what stands in the array from there on; what it has changed goes back.
Did nTail(Call& c) {  // array, index
    const long long    i = c.pos[1].i;
    std::vector<Value> all;
    if (c.pos[0].is(Sort::Bytes)) {
        const Bytes& b = *static_cast<Bytes*>(c.pos[0].o);
        for (size_t k = 0; k < b.size(); ++k) all.push_back(Value::of(static_cast<long long>(static_cast<unsigned char>(b.data()[k]))));
    } else if (c.pos[0].is(Sort::List)) all = static_cast<List*>(c.pos[0].o)->v;
    if (i < 0 || i > static_cast<long long>(all.size())) return c.raise("IndexError", "element " + std::to_string(i) + " of an array that has " + std::to_string(all.size()) + " (a real one would read or overwrite other memory)");
    const Value l = c.m.list(std::vector<Value>(all.begin() + static_cast<std::ptrdiff_t>(i), all.end()));
    static_cast<List*>(l.o)->fixed = true;
    return c.give(l);
}
Did nBack(Call& c) {  // array, index, what the function was given, and how it was before
    const auto &now = static_cast<List*>(c.pos[2].o)->v, &was = static_cast<List*>(c.pos[3].o)->v;
    for (size_t k = 0; k < now.size() && k < was.size(); ++k) {
        if (now[k].t == was[k].t && now[k].i == was[k].i) continue;
        const size_t at = static_cast<size_t>(c.pos[1].i) + k;
        if (c.pos[0].is(Sort::Bytes)) {
            Bytes& b = *static_cast<Bytes*>(c.pos[0].o);
            if (at < b.size() && b.open) b.data()[at] = static_cast<char>(now[k].i);
        } else if (at < static_cast<List*>(c.pos[0].o)->v.size()) {
            static_cast<List*>(c.pos[0].o)->v[at] = now[k];
        }
    }
    return c.nothing();
}
// Values as the bytes that a real board has in its memory, the lowest one first. how: see Writer::layout().
void lay(const Value& v, const Value& how, char* to) {
    if (how.is(Sort::List)) {
        const auto& h = static_cast<List*>(how.o)->v;
        if (v.is(Sort::List))
            for (size_t k = 0; k < static_cast<size_t>(h[0].i) && k < static_cast<List*>(v.o)->v.size(); ++k) lay(static_cast<List*>(v.o)->v[k], h[1], to + static_cast<long long>(k) * h[2].i);
    } else if (how.is(Sort::Tuple)) {
        if (!v.is(Sort::Instance)) return;
        for (const Value& one : static_cast<List*>(how.o)->v) {
            const auto& f = static_cast<List*>(one.o)->v;
            for (const auto& [k, w] : static_cast<Instance*>(v.o)->attrs)
                if (k == f[0].i) lay(w, f[1], to + f[2].i);
        }
    } else {
        const CType         t = static_cast<CType>(how.i);
        const int           n = bytesOf(t);
        const float         s = static_cast<float>(v.real());
        const double        d = v.real();
        unsigned long long  u = static_cast<unsigned long long>(v.t == Value::tFloat ? static_cast<long long>(v.f) : v.i);
        if (t == cF32) std::memcpy(to, &s, 4);
        else if (t == cF64) std::memcpy(to, &d, 8);
        else
            for (int k = 0; k < n; ++k, u >>= 8) to[k] = static_cast<char>(u & 255);
    }
}
Value read(const char* from, const Value& how, const Value& into) {
    if (how.is(Sort::List)) {
        const auto& h = static_cast<List*>(how.o)->v;
        if (into.is(Sort::List))
            for (size_t k = 0; k < static_cast<size_t>(h[0].i) && k < static_cast<List*>(into.o)->v.size(); ++k) {
                const Value was                    = static_cast<List*>(into.o)->v[k];
                static_cast<List*>(into.o)->v[k] = read(from + static_cast<long long>(k) * h[2].i, h[1], was);
            }
        return into;
    }
    if (how.is(Sort::Tuple)) {
        if (!into.is(Sort::Instance)) return into;
        for (const Value& one : static_cast<List*>(how.o)->v) {
            const auto& f = static_cast<List*>(one.o)->v;
            for (auto& [k, w] : static_cast<Instance*>(into.o)->attrs)
                if (k == f[0].i) w = read(from + f[2].i, f[1], Value(w));
        }
        return into;
    }
    const CType t = static_cast<CType>(how.i);
    const int   n = bytesOf(t);
    if (t == cF32) {
        float x;
        std::memcpy(&x, from, 4);
        return Value::of(static_cast<double>(x));
    }
    if (t == cF64) {
        double x;
        std::memcpy(&x, from, 8);
        return Value::of(x);
    }
    unsigned long long u = 0;
    for (int k = n; k-- > 0;) u = u << 8 | static_cast<unsigned char>(from[k]);
    if (t == cBool) return Value::of(u ? 1 : 0);
    if (!isUnsigned(t) && n < 8 && (u >> (8 * n - 1) & 1)) u |= ~0ull << (8 * n);
    return Value::of(static_cast<long long>(u));
}
long long roomIn(const Value& how) {  // how many bytes that needs
    if (how.is(Sort::List)) return static_cast<List*>(how.o)->v[0].i * static_cast<List*>(how.o)->v[2].i;
    if (!how.is(Sort::Tuple)) return bytesOf(static_cast<CType>(how.i));
    long long most = 0;
    for (const Value& one : static_cast<List*>(how.o)->v) most = std::max(most, static_cast<List*>(one.o)->v[2].i + roomIn(static_cast<List*>(one.o)->v[1]));
    return most;
}
Did nLaid(Call& c) {  // value, how: its bytes
    std::string b(static_cast<size_t>(roomIn(c.pos[1])), '\0');
    c.m.toil(b.size());
    lay(c.pos[0], c.pos[1], &b[0]);
    return c.give(c.m.data(b));
}
Did nMeans(Call& c) {  // bytes, how, an array or object that they are to fill: what they mean
    std::string b = c.pos[0].is(Sort::Bytes) ? std::string(static_cast<Bytes*>(c.pos[0].o)->data(), static_cast<Bytes*>(c.pos[0].o)->size()) : std::string();
    b.resize(static_cast<size_t>(std::max(roomIn(c.pos[1]), static_cast<long long>(b.size()))) + 1, '\0');
    c.m.toil(b.size());
    return c.give(read(b.data(), c.pos[1], c.n > 2 ? c.pos[2] : Value::none()));
}
// An array seen as one of another type: a copy, in which the same bytes mean something else.
Did nOther(Call& c) {  // array, the type of its elements, the other one
    if (!c.pos[0].is(Sort::List)) return c.nothing();
    const std::vector<Value>& all = static_cast<List*>(c.pos[0].o)->v;
    const CType               from = static_cast<CType>(c.pos[1].i), to = static_cast<CType>(c.pos[2].i);
    const size_t              one = static_cast<size_t>(bytesOf(from)), next = static_cast<size_t>(bytesOf(to));
    std::string               b(all.size() * one + 8, '\0');
    c.m.toil(all.size() * one);
    for (size_t k = 0; k < all.size(); ++k) lay(seenAs(all[k], from), c.pos[1], &b[k * one]);
    std::vector<Value> r(all.size() * one / next);
    for (size_t k = 0; k < r.size(); ++k) r[k] = read(&b[k * next], c.pos[2], Value::none());
    const Value v = c.m.list(std::move(r));
    static_cast<List*>(v.o)->fixed = true;
    return c.give(v);
}
// malloc() and its like: how many bytes, 0 malloc, 1 ps_malloc, 2 heap_caps_malloc, that one's wishes, bytes of an element, its type. NULL: so much is not there in one piece.
Did nAllot(Call& c) {
    const long long bytes = c.pos[0].i, how = c.pos[1].i, one = std::max(1ll, c.pos[3].i);
    const bool      esp = std::strcmp(c.m.pace.board, "ESP32") == 0, outside = how == 1 || (how == 2 && (c.pos[2].i & 1024));
    const double    most = outside || (how == 0 && bytes > 16384 && c.m.pace.extra > 0.0) ? c.m.pace.extra : c.m.pace.intBits == 16 ? 1400.0 : esp ? 110580.0 : 190000.0;
    if (bytes <= 0 || static_cast<double>(bytes) > most) return c.nothing();
    const long long n = bytes / one;
    if (n > kLongest) return c.raise("MemoryError", "an array cannot have this length: " + std::to_string(n));
    const auto  type = static_cast<CType>(c.pos[4].i);
    const Value v    = c.m.list(std::vector<Value>(static_cast<size_t>(n), type == cF32 || type == cF64 ? Value::of(0.0) : Value::of(0)));
    static_cast<List*>(v.o)->fixed = true, static_cast<List*>(v.o)->cells = static_cast<signed char>(type);
    return c.give(v);
}
Did nSure(Call& c) { return c.give(c.pos[0].is(Sort::Str) ? c.pos[0] : c.m.str("")); }  // a text from a library
Did nRow(Call& c) {  // new int[n]: how many, the first of them
    const long long n = c.pos[0].i;
    if (n < 0 || n > kLongest) return c.raise("MemoryError", "an array cannot have this length: " + std::to_string(n));
    const Value l = c.m.list(std::vector<Value>(static_cast<size_t>(n), c.pos[1]));
    static_cast<List*>(l.o)->fixed = true;
    return c.give(l);
}
Did nBox(Call& c) {  // a variable that others have the address of lives in one
    const Value v = c.m.list({c.pos[0]});
    static_cast<List*>(v.o)->fixed = true;
    return c.give(v);
}
Did nServo(Call& c) { return c.give(newGadget(c.m, "Servo")); }
Did nSecond(Call& c) { return c.m.spawn(Value(c.pos[0]), {}, c.f.clock), c.nothing(); }
Did nSerial(Call& c) { return c.give(newGadget(c.m, "Serial")); }

// Texts
Did tChar(Call& c) { return c.give(c.m.str(c.pos[0].i ? std::string(1, static_cast<char>(c.pos[0].i)) : std::string())); }
Did tNumber(Call& c) {  // a number, how many decimals or in which base, and how many bits it has
    if (c.pos[0].t == Value::tFloat) {
        char b[80];
        std::snprintf(b, sizeof b, "%.*f", static_cast<int>(std::clamp(c.whole(1, nullptr, 2), 0ll, 20ll)), c.pos[0].f);
        return c.give(c.m.str(b));
    }
    return c.give(c.m.str(inBase(c.pos[0].i, c.whole(1, nullptr, 10), static_cast<int>(c.whole(2, nullptr, 64)), false)));
}
// Char arrays: numbers, with a 0 where the text ends.
std::vector<Value>& cells(const Value& v) {
    static std::vector<Value> none;  // (a pointer that leads nowhere)
    return v.is(Sort::List) ? static_cast<List*>(v.o)->v : (none.clear(), none);
}
bool spell(Call& c, const Value& v, std::string& s) {
    for (const Value& k : cells(v)) {
        if (k.i == 0) return true;
        s += static_cast<char>(k.i);
    }
    c.raise("IndexError", "there is no 0 at the end of this char array: a real one would go on reading other memory");
    return false;
}
// Writes a text from a place on, and the 0 that ends it.
bool writeInto(Call& c, const Value& v, const std::string& s, size_t from = 0, bool end = true) {
    std::vector<Value>& to   = cells(v);
    const size_t        need = from + s.size() + (end ? 1 : 0);
    const bool          sign = c.m.pace.intBits == 16;
    if (need > to.size()) {
        c.raise("IndexError", "this text needs " + std::to_string(need) + " characters" + (end ? " with the 0 at its end" : "") + ", and the char array has " + std::to_string(to.size()) +
                                  " (a real one would overwrite other memory)");
        return false;
    }
    for (size_t i = 0; i < s.size(); ++i) to[from + i] = Value::of(sign ? static_cast<long long>(static_cast<signed char>(s[i])) : static_cast<long long>(static_cast<unsigned char>(s[i])));
    if (end) to[need - 1] = Value::of(0);
    return true;
}
Did tSpelled(Call& c) {  // the text in a char array
    std::string s;
    return spell(c, c.pos[0], s) ? c.give(c.m.str(s)) : Did::Raise;
}
// A void* leads to an array, an object or a text, or it is a number: the value itself still is that. An array is told what its elements are.
Did nHide(Call& c) {  // what it leads to, the type of the elements
    if (c.pos[0].is(Sort::List)) static_cast<List*>(c.pos[0].o)->cells = static_cast<signed char>(c.pos[1].i);
    return c.give(c.pos[0]);
}
constexpr int kItself = 100;
Did nSeen(Call& c) {  // a void*, what it is seen as: numbers of this type, kItself +: one itself, cChars: a text, a class or nothing: an object
    const Value &v = c.pos[0], &as = c.pos[1];
    const bool   nowhere = v.nothing() || (v.t == Value::tInt && v.i == 0);
    if (as.t != Value::tInt) {
        if (nowhere) return c.give(Value::none());
        if (v.is(Sort::Gadget) || (v.is(Sort::Instance) && (!as.is(Sort::Class) || c.m.subclass(static_cast<Instance*>(v.o)->cls, as)))) return c.give(v);
        return c.raise("TypeError", "this void* leads to something else than an object of this class");
    }
    if (as.i >= kItself) {
        if (nowhere || v.t == Value::tInt) return c.give(Value::of(nowhere ? 0ll : v.i));
        return c.raise("TypeError", "this void* leads to something, and where that lies in the memory means nothing here: *(int*)p reads what is there");
    }
    if (as.i == cChars) {
        std::string s;
        if (nowhere || v.is(Sort::Str)) return c.give(nowhere ? c.m.str("") : v);
        return v.is(Sort::List) && isCharacter(static_cast<CType>(static_cast<List*>(v.o)->cells)) ? spell(c, v, s) ? c.give(c.m.str(s)) : Did::Raise : c.raise("TypeError", "this void* does not lead to a text");
    }
    if (nowhere) return c.give(Value::none());
    if (!v.is(Sort::List)) return c.raise("TypeError", std::string("this void* ") + (v.t == Value::tInt ? "is a number itself: (int)p" : v.is(Sort::Str) ? "leads to a text: (const char*)p" : "leads to an object"));
    const CType is = static_cast<CType>(static_cast<List*>(v.o)->cells), to = static_cast<CType>(as.i);
    if (is != cVoid && ((is >= cF32) != (to >= cF32) || bytesOf(is) != bytesOf(to))) return c.raise("TypeError", std::string("this void* leads to ") + nameOf(is) + ", and is read as if it led to " + nameOf(to));
    return c.give(v);
}
Did tCells(Call& c) {  // a char array with a text in it, and how long it is (0: as long as the text needs)
    const std::string& s = text(c.pos[0]);
    const Value        v = c.m.list(std::vector<Value>(std::max(s.size() + 1, static_cast<size_t>(c.whole(1, nullptr, 0))), Value::of(0)));
    static_cast<List*>(v.o)->fixed = true;
    return writeInto(c, v, s) ? c.give(v) : Did::Raise;
}
template <int Which>  // 0 strcpy(to, from), 1 strcat, 2 strncpy(to, from, n), 3 strncat
Did tInto(Call& c) {
    std::string s = text(c.pos[1]), was;
    if constexpr (Which % 2 == 1) {
        if (!spell(c, c.pos[0], was)) return Did::Raise;
    }
    if constexpr (Which >= 2) {
        const size_t n = static_cast<size_t>(std::clamp(c.pos[2].i, 0ll, 1000000ll));
        if constexpr (Which == 2) return s.resize(n, '\0'), writeInto(c, c.pos[0], s, 0, false) ? c.give(c.pos[1]) : Did::Raise;  // (no 0 behind a text that fills it)
        s.resize(std::min(n, s.size()));
    }
    return writeInto(c, c.pos[0], s, was.size()) ? c.give(c.m.str(was + s)) : Did::Raise;
}
Did tToArray(Call& c) {  // text, array, its length, the first character, bytes without a sign?
    const long long   n = c.pos[2].i, from = c.pos[3].i;
    const std::string s = text(c.pos[0]);
    if (n < 1) return c.nothing();
    if (!writeInto(c, c.pos[1], from < 0 || from >= static_cast<long long>(s.size()) ? "" : s.substr(static_cast<size_t>(from), static_cast<size_t>(n - 1)))) return Did::Raise;
    if (c.pos[4].i)
        for (Value& v : cells(c.pos[1])) v = Value::of(static_cast<int>(v.i & 255));
    return c.nothing();
}
Did tItoa(Call& c) {  // number, char array, base, bits
    const std::string s = inBase(c.pos[0].i, c.pos[2].i, static_cast<int>(c.pos[3].i), false);
    return writeInto(c, c.pos[1], s) ? c.give(c.m.str(s)) : Did::Raise;
}
Did tMemset(Call& c) {  // array, byte, how many bytes, bytes of an element, its type
    std::vector<Value>& to    = cells(c.pos[0]);
    const long long     bytes = c.pos[2].i, one = c.pos[3].i;
    const auto          x     = static_cast<unsigned long long>(c.pos[1].i & 255);
    if (bytes < 0 || bytes > one * static_cast<long long>(to.size()))
        return c.raise("IndexError", "memset() with " + std::to_string(bytes) + " bytes, and the array has " + std::to_string(one * static_cast<long long>(to.size())) + " (a real one would overwrite other memory)");
    unsigned long long all = 0;
    for (long long i = 0; i < one; ++i) all = all << 8 | x;
    for (long long i = 0; i < bytes / one; ++i) to[static_cast<size_t>(i)] = castTo(Value::of(static_cast<long long>(all)), static_cast<int>(c.pos[4].i));
    return c.nothing();
}
template <int Bytes_>  // of an element
Did tMemcpy(Call& c) {  // to, from, how many bytes
    std::vector<Value>&       to = cells(c.pos[0]);
    const std::vector<Value>  from = c.pos[1].is(Sort::List) ? static_cast<List*>(c.pos[1].o)->v : std::vector<Value>();
    const long long           n = c.pos[2].i / Bytes_, room = static_cast<long long>(std::min(to.size(), from.size()));
    if (n < 0 || n > room) return c.raise("IndexError", "memcpy() with " + std::to_string(c.pos[2].i) + " bytes, and one of the arrays has " + std::to_string(room * Bytes_) + " (a real one would overwrite other memory)");
    std::copy(from.begin(), from.begin() + static_cast<std::ptrdiff_t>(n), to.begin());
    return c.nothing();
}
Did tMemcpyOther(Call& c) {  // the same between two types; the last two: what the arrays are made of
    const CType     to = static_cast<CType>(c.pos[3].i), from = static_cast<CType>(c.pos[4].i);
    const long long n = c.pos[2].i, room = static_cast<long long>(std::min(cells(c.pos[0]).size() * static_cast<size_t>(bytesOf(to)), cells(c.pos[1]).size() * static_cast<size_t>(bytesOf(from))));
    if (n < 0 || n > room) return c.raise("IndexError", "memcpy() with " + std::to_string(n) + " bytes, and one of the arrays has " + std::to_string(room) + " (a real one would overwrite other memory)");
    const size_t one = static_cast<size_t>(bytesOf(to)), old = static_cast<size_t>(bytesOf(from)), bytes = static_cast<size_t>(n);
    std::string  b(bytes + 16, '\0');
    char         part[8] = {};
    for (size_t k = 0; k * old < bytes; ++k) lay(seenAs(cells(c.pos[1])[k], from), c.pos[4], part), b.replace(k * old, old, part, old);
    std::vector<Value>& all = cells(c.pos[0]);
    for (size_t k = 0; k * one < bytes; ++k) {
        if (bytes - k * one < one) lay(seenAs(all[k], to), c.pos[3], part), b.replace(bytes, one, part + (bytes - k * one), one - (bytes - k * one));  // (the end of it stays)
        all[k] = read(&b[k * one], c.pos[3], Value::none());
    }
    c.m.toil(bytes);
    return c.nothing();
}
std::string asBytes(const Value& v, long long one) {  // how it stands in the memory; one: how many bytes an element has (below 0: with decimals), 0: a text
    if (v.is(Sort::Str)) return text(v) + '\0';
    std::string b;
    for (const Value& x : v.is(Sort::List) ? static_cast<List*>(v.o)->v : std::vector<Value>()) {
        unsigned char    p[8] = {};
        const Value      k    = std::abs(one) < 4 ? x : seenAs(x, one == -4 ? cF32 : one == -8 ? cF64 : one == 4 ? cU32 : cU64);
        const float      f = static_cast<float>(k.real());
        const double     d = k.real();
        const long long  w = k.i;
        std::memcpy(p, one == -4 ? static_cast<const void*>(&f) : one == -8 ? static_cast<const void*>(&d) : &w, one == -4 ? 4 : 8);
        b.append(reinterpret_cast<const char*>(p), static_cast<size_t>(std::abs(one)));
    }
    return b;
}
Did tMemcmp(Call& c) {  // two arrays or texts, how many bytes, how many an element of each has
    const std::string a = asBytes(c.pos[0], c.pos[3].i), b = asBytes(c.pos[1], c.pos[4].i);
    const long long   n = c.pos[2].i, room = static_cast<long long>(std::min(a.size(), b.size()));
    if (n < 0 || n > room) return c.raise("IndexError", "memcmp() with " + std::to_string(n) + " bytes, and one of the two has " + std::to_string(room) + " (a real one would go on in other memory)");
    const int d = std::memcmp(a.data(), b.data(), static_cast<size_t>(n));
    return c.give(Value::of(d < 0 ? -1 : d > 0 ? 1 : 0));
}
Did tFrom(Call& c) {  // strchr, strstr: the text from there on, where the other one begins
    const size_t at = text(c.pos[0]).find(text(c.pos[1]));
    return c.give(c.m.str(at == std::string::npos ? std::string() : text(c.pos[0]).substr(at)));
}
Did tFromLast(Call& c) {
    const size_t at = text(c.pos[0]).rfind(text(c.pos[1]));
    return c.give(c.m.str(at == std::string::npos ? std::string() : text(c.pos[0]).substr(at)));
}
Did tToken(Call& c) {  // strtok: a new text or not, the text, what separates; the rest waits in a variable with the name .strtok
    Value&             kept = c.m.globals[static_cast<size_t>(c.m.name(".strtok"))];
    const std::string  all = c.pos[0].i ? text(c.pos[1]) : kept.is(Sort::Str) ? text(kept) : std::string(), by = text(c.pos[2]);
    const size_t       a = all.find_first_not_of(by), b = a == std::string::npos ? a : all.find_first_of(by, a);
    kept = c.m.str(b == std::string::npos ? std::string() : all.substr(b + 1));
    return c.give(c.m.str(a == std::string::npos ? std::string() : all.substr(a, b == std::string::npos ? b : b - a)));
}
Did tScan(Call& c) {  // sscanf: text, how, boxes; gives how many it could fill
    const std::string s = text(c.pos[0]), how = text(c.pos[1]);
    const bool        small_ = c.m.pace.intBits == 16;
    size_t            i = 0;
    int               done = 0, box = 2;
    const auto        blank = [&] { while (i < s.size() && (s[i] == ' ' || (s[i] >= 9 && s[i] <= 13))) ++i; };
    for (size_t k = 0; k < how.size(); ++k) {
        if (how[k] == ' ' || (how[k] >= 9 && how[k] <= 13)) {
            blank();
            continue;
        }
        if (how[k] != '%' || (k + 1 < how.size() && how[k + 1] == '%')) {
            if (how[k] == '%') ++k;
            if (i >= s.size() || s[i] != how[k]) break;
            ++i;
            continue;
        }
        ++k;
        const bool skips = k < how.size() && how[k] == '*';
        if (skips) ++k;
        size_t most = 0;
        for (; k < how.size() && how[k] >= '0' && how[k] <= '9'; ++k) most = std::min<size_t>(most * 10 + static_cast<size_t>(how[k] - '0'), 100000);
        while (k < how.size() && (how[k] == 'l' || how[k] == 'h')) ++k;
        const char type = k < how.size() ? how[k] : 0;
        if (type == 'f' && small_) return c.raise("ValueError", "an Uno's sscanf() cannot read numbers with decimals (%f): use atof() or .toFloat()");
        if (std::strchr("diuxXfgesc", type) == nullptr || type == 0) return c.raise("ValueError", "sscanf() does not know %" + std::string(1, type ? type : ' ') + " here");
        if (type != 'c') blank();
        const size_t from = i, end = most ? std::min(s.size(), i + most) : type == 'c' ? std::min(s.size(), i + 1) : s.size();
        Value        v;
        if (type == 'c' || type == 's') {
            while (i < end && (type == 'c' || !(s[i] == ' ' || (s[i] >= 9 && s[i] <= 13)))) ++i;
            if (i == from) break;
        } else {
            const std::string part = s.substr(from, end - from);
            char*             stop = nullptr;
            v = type == 'f' || type == 'g' || type == 'e' ? Value::of(std::strtod(part.c_str(), &stop)) : Value::of(static_cast<long long>(std::strtoll(part.c_str(), &stop, type == 'x' || type == 'X' ? 16 : type == 'i' ? 0 : 10)));
            if (stop == part.c_str()) break;
            i += static_cast<size_t>(stop - part.c_str());
        }
        if (skips) continue;
        if (box >= c.n) return c.raise("ValueError", "sscanf(): there is no variable for one of the values (a real one would write anywhere)");
        std::vector<Value>& to = cells(c.pos[box++]);
        if (type == 's') {
            if (!writeInto(c, c.pos[box - 1], s.substr(from, i - from))) return Did::Raise;
        } else if (to.empty()) {
            return c.raise("ValueError", "sscanf() needs places to write to: &name");
        } else if (type == 'c') {
            to[0] = Value::of(static_cast<long long>(s[from]));
        } else {
            to[0] = to[0].t == Value::tFloat ? Value::of(v.real()) : v.t == Value::tFloat ? Value::of(static_cast<long long>(v.f)) : v;
        }
        ++done;
    }
    return c.give(Value::of(done == 0 && s.find_first_not_of(" \t\r\n") == std::string::npos ? -1ll : static_cast<long long>(done)));
}
Did tStrtol(Call& c) { return c.give(Value::of(static_cast<long long>(std::strtoll(text(c.pos[0]).c_str(), nullptr, static_cast<int>(std::clamp(c.pos[1].i, 0ll, 36ll)))))); }
template <int Up>
Did tCase(Call& c) {
    const long long k = c.pos[0].i;
    return c.give(Value::of(Up && k >= 'a' && k <= 'z' ? k - 32 : !Up && k >= 'A' && k <= 'Z' ? k + 32 : k));
}
Did tCompareSome(Call& c) {  // strncmp
    const size_t n = static_cast<size_t>(std::clamp(c.pos[2].i, 0ll, 1000000ll));
    const int    d = text(c.pos[0]).substr(0, n).compare(text(c.pos[1]).substr(0, n));
    return c.give(Value::of(d < 0 ? -1 : d > 0 ? 1 : 0));
}
Did tLength(Call& c) { return c.give(Value::of(static_cast<long long>(text(c.pos[0]).size()))); }
Did tJoin(Call& c) {
    if (text(c.pos[0]).size() > 100000) return c.raise("MemoryError", "the text gets too long");
    return c.give(c.m.str(text(c.pos[0]) + text(c.pos[1])));
}
Did tFind(Call& c) {
    const size_t at = text(c.pos[0]).find(text(c.pos[1]), static_cast<size_t>(std::max(0ll, c.whole(2, nullptr, 0))));
    return c.give(Value::of(at == std::string::npos ? -1ll : static_cast<long long>(at)));
}
Did tFindLast(Call& c) {
    const size_t at = text(c.pos[0]).rfind(text(c.pos[1]));
    return c.give(Value::of(at == std::string::npos ? -1ll : static_cast<long long>(at)));
}
Did tPart(Call& c) {
    const std::string& s = text(c.pos[0]);
    long long          n = static_cast<long long>(s.size()), a = std::clamp(c.whole(1, nullptr, 0), 0ll, n), b = std::clamp(c.whole(2, nullptr, n), 0ll, n);
    if (a > b) std::swap(a, b);
    return c.give(c.m.str(s.substr(static_cast<size_t>(a), static_cast<size_t>(b - a))));
}
Did tToInt(Call& c) { return c.give(Value::of(static_cast<long long>(std::strtoll(text(c.pos[0]).c_str(), nullptr, 10)))); }
Did tToFloat(Call& c) { return c.give(Value::of(std::atof(text(c.pos[0]).c_str()))); }
std::string lowered(std::string s) {
    for (char& k : s) k = k >= 'A' && k <= 'Z' ? static_cast<char>(k + 32) : k;
    return s;
}
Did tCompare(Call& c) {
    const int d = text(c.pos[0]).compare(text(c.pos[1]));
    return c.give(Value::of(d < 0 ? -1 : d > 0 ? 1 : 0));
}
Did tCompareLowered(Call& c) {
    const int d = lowered(text(c.pos[0])).compare(lowered(text(c.pos[1])));
    return c.give(Value::of(d < 0 ? -1 : d > 0 ? 1 : 0));
}
Did tEquals(Call& c) { return c.give(Value::of(text(c.pos[0]) == text(c.pos[1]) ? 1 : 0)); }
Did tEqualsLowered(Call& c) { return c.give(Value::of(lowered(text(c.pos[0])) == lowered(text(c.pos[1])) ? 1 : 0)); }
Did tStarts(Call& c) { return c.give(Value::of(text(c.pos[0]).compare(0, text(c.pos[1]).size(), text(c.pos[1])) == 0 ? 1 : 0)); }
Did tEnds(Call& c) {
    const std::string &s = text(c.pos[0]), &t = text(c.pos[1]);
    return c.give(Value::of(t.size() <= s.size() && s.compare(s.size() - t.size(), t.size(), t) == 0 ? 1 : 0));
}
Did tEmpty(Call& c) { return c.give(Value::of(text(c.pos[0]).empty() ? 1 : 0)); }
Did tSame(Call& c) { return c.give(c.pos[0]); }
Did tTrim(Call& c) {
    const std::string& s = text(c.pos[0]);
    const size_t       a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return c.give(c.m.str(a == std::string::npos ? "" : s.substr(a, b - a + 1)));
}
Did tLower(Call& c) { return c.give(c.m.str(lowered(text(c.pos[0])))); }
Did tUpper(Call& c) {
    std::string s = text(c.pos[0]);
    for (char& k : s) k = k >= 'a' && k <= 'z' ? static_cast<char>(k - 32) : k;
    return c.give(c.m.str(s));
}
Did tReplace(Call& c) {
    const std::string &s = text(c.pos[0]), &a = text(c.pos[1]), &b = text(c.pos[2]);
    std::string        r;
    size_t             from = 0;
    for (size_t at; !a.empty() && (at = c.m.search(s, a, from)) != std::string::npos; from = at + a.size()) {
        r.append(s, from, at - from).append(b);
        if (r.size() > 100000) return c.raise("MemoryError", "the text gets too long");
    }
    return c.give(c.m.str(r.append(s, from, std::string::npos)));
}
Did tRemove(Call& c) {
    std::string     s = text(c.pos[0]);
    const long long a = c.whole(1, nullptr, 0), n = c.whole(2, nullptr, 1 << 30);
    if (a >= 0 && a < static_cast<long long>(s.size()) && n > 0) s.erase(static_cast<size_t>(a), static_cast<size_t>(n));
    return c.give(c.m.str(s));
}
Did tPut(Call& c) {  // text, place, character
    std::string     s = text(c.pos[0]);
    const long long i = c.pos[1].i, n = static_cast<long long>(s.size());
    if (i < 0 || i > n) return i < 0 ? c.raise("IndexError", "a text has no character " + std::to_string(i)) : c.give(c.pos[0]);
    if (c.pos[2].i == 0) s.resize(static_cast<size_t>(i));  // the zero that ends a text
    else if (i == n) s += static_cast<char>(c.pos[2].i);
    else s[static_cast<size_t>(i)] = static_cast<char>(c.pos[2].i);
    return c.give(c.m.str(s));
}
Did tPrintf(Call& c) {  // char array, how many characters at most (0: any number), how, values
    std::string out;
    if (!formatC(c.m, text(c.pos[2]), std::vector<Value>(c.pos + 3, c.pos + c.n), out)) return Did::Raise;
    const long long most = c.pos[1].i, all = static_cast<long long>(out.size());
    if (most > 0) out.resize(static_cast<size_t>(std::min(all, most - 1)));
    return writeInto(c, c.pos[0], out) ? c.give(Value::of(all)) : Did::Raise;
}
Did tFormat(Call& c) {  // the same as a text: how, values
    std::string out;
    return formatC(c.m, text(c.pos[0]), std::vector<Value>(c.pos + 1, c.pos + c.n), out) ? c.give(c.m.str(out)) : Did::Raise;
}
Did tDtostrf(Call& c) {  // value, width, decimals, char array
    char b[120];
    std::snprintf(b, sizeof b, "%*.*f", static_cast<int>(std::clamp(c.pos[1].i, -80ll, 80ll)), static_cast<int>(std::clamp(c.pos[2].i, 0ll, 20ll)), c.pos[0].real());
    return writeInto(c, c.pos[3], b) ? c.give(c.m.str(b)) : Did::Raise;
}
template <int Which>
Did tIs(Call& c) {
    const long long k = c.pos[0].i;
    const bool      digit = k >= '0' && k <= '9', letter = (k | 32) >= 'a' && (k | 32) <= 'z';
    const bool      upper = k >= 'A' && k <= 'Z', hex = digit || ((k | 32) >= 'a' && (k | 32) <= 'f'), shown = k > 32 && k < 127;
    return c.give(Value::of((Which == 0 ? digit : Which == 1 ? letter : Which == 2 ? digit || letter : Which == 3 ? k == ' ' || (k >= 9 && k <= 13) : Which == 4 ? upper : Which == 5 ? letter && !upper :
                             Which == 6 ? hex : Which == 7 ? shown && !digit && !letter : shown || k == ' ') ? 1 : 0));
}

// What functions take and give: i int, l long, u unsigned long, d a number with decimals, s a text, c a character or text, b a char array to
// write into, f the name of a function, * anything; after a | what may be left out.
struct Known {
    const char* name;
    CType       gives;  // cVoid: nothing; cArray: an int as wide as the board's
    const char* takes;
    NativeFn    fn;     // null: one of gadgets.cpp
    int         where = 0;  // on which boards only: a sum of these; 0: everywhere
};
enum { OnEsp = 1, OnPico = 2, OnAvr = 4 };
const Known kFunctions[] = {
    {"pinMode", cVoid, "ii", nullptr}, {"digitalWrite", cVoid, "ii", nullptr}, {"digitalRead", cArray, "i", nullptr}, {"analogRead", cArray, "i", nullptr}, {"analogReadMilliVolts", cU32, "i", nullptr, OnEsp}, {"analogWrite", cVoid, "ii", nullptr},
    {"dacWrite", cVoid, "ii", nullptr, OnEsp}, {"tone", cVoid, "iu|u", nullptr}, {"noTone", cVoid, "i", nullptr}, {"pulseIn", cU32, "ii|u", nullptr}, {"shiftOut", cVoid, "iiii", nullptr}, {"shiftIn", cU8, "iii", nullptr}, {"delay", cVoid, "u", nullptr},
    {"delayMicroseconds", cVoid, "u", nullptr}, {"millis", cU32, "", nullptr}, {"micros", cU32, "", nullptr}, {"random", cI32, "l|l", nullptr}, {"randomSeed", cVoid, "u", nullptr},
    {"digitalPinToInterrupt", cArray, "i", nullptr}, {"attachInterrupt", cVoid, "ifi", nullptr}, {"detachInterrupt", cVoid, "i", nullptr}, {"noInterrupts", cVoid, "", nullptr},
    {"interrupts", cVoid, "", nullptr}, {"yield", cVoid, "", nullptr}, {"analogReference", cVoid, "i", nullptr, OnAvr}, {"analogReadResolution", cVoid, "i", nullptr, OnEsp | OnPico},
    {"analogWriteResolution", cVoid, "i", nullptr, OnEsp | OnPico}, {"ledcAttach", cBool, "idi", nullptr, OnEsp}, {"ledcWrite", cBool, "iu", nullptr, OnEsp},
    {"ledcSetup", cU32, "idi", nullptr, OnEsp}, {"ledcAttachPin", cVoid, "ii", nullptr, OnEsp}, {"ledcDetach", cBool, "i", nullptr, OnEsp}, {"ledcDetachPin", cVoid, "i", nullptr, OnEsp},
    {"ledcRead", cU32, "i", nullptr, OnEsp}, {"ledcReadFreq", cU32, "i", nullptr, OnEsp}, {"ledcChangeFrequency", cU32, "idi", nullptr, OnEsp}, {"ledcWriteTone", cU32, "id", nullptr, OnEsp},
    {"ledcWriteNote", cU32, "iii", nullptr, OnEsp}, {"analogWriteFrequency", cVoid, "u|u", nullptr, OnEsp}, {"analogSetAttenuation", cVoid, "i", nullptr, OnEsp},
    {"analogSetPinAttenuation", cVoid, "ii", nullptr, OnEsp}, {"esp_random", cU32, "", nullptr, OnEsp}, {"analogWriteFreq", cVoid, "u", nullptr, OnPico}, {"analogWriteRange", cVoid, "u", nullptr, OnPico},
    {"wdt_enable", cVoid, "i", nullptr, OnAvr}, {"wdt_reset", cVoid, "", nullptr, OnAvr}, {"wdt_disable", cVoid, "", nullptr, OnAvr},
    {"map", cI32, "lllll", nMap}, {"round", cI32, "d", nRound}, {"isnan", cBool, "d", nIsnan}, {"bitRead", cArray, "ui", nBit},
    {"isinf", cArray, "d", nIsinf}, {"isfinite", cBool, "d", nIsfinite}, {"signbit", cArray, "d", nSignbit}, {"ldexp", cF64, "di", nLdexp}, {"lround", cI32, "d", nWhole}, {"lroundf", cI32, "d", nWhole},
    {"rand", cArray, "", nullptr}, {"srand", cVoid, "u", nullptr}, {"labs", cI32, "l", nAbs}, {"lrint", cI32, "d", nEven}, {"lrintf", cI32, "d", nEven},
    {"strcpy", cChars, "bs", tInto<0>}, {"strcat", cChars, "bs", tInto<1>}, {"strncpy", cChars, "bsu", tInto<2>}, {"strncat", cChars, "bsu", tInto<3>}, {"dtostrf", cChars, "diib", tDtostrf},
    {"strlen", cArray, "s", tLength}, {"strcmp", cArray, "ss", tCompare}, {"strncmp", cArray, "ssu", tCompareSome}, {"atoi", cArray, "s", tToInt}, {"atol", cI32, "s", tToInt}, {"atof", cF64, "s", tToFloat},
    {"isDigit", cBool, "i", tIs<0>}, {"isAlpha", cBool, "i", tIs<1>}, {"isAlphaNumeric", cBool, "i", tIs<2>}, {"isSpace", cBool, "i", tIs<3>}, {"isdigit", cBool, "i", tIs<0>},
    {"isWhitespace", cBool, "i", tIs<3>}, {"isalpha", cBool, "i", tIs<1>}, {"isalnum", cBool, "i", tIs<2>}, {"isspace", cBool, "i", tIs<3>}, {"isUpperCase", cBool, "i", tIs<4>}, {"isupper", cBool, "i", tIs<4>},
    {"isLowerCase", cBool, "i", tIs<5>}, {"islower", cBool, "i", tIs<5>}, {"isHexadecimalDigit", cBool, "i", tIs<6>}, {"isxdigit", cBool, "i", tIs<6>}, {"isPunct", cBool, "i", tIs<7>}, {"ispunct", cBool, "i", tIs<7>},
    {"isPrintable", cBool, "i", tIs<8>}, {"isprint", cBool, "i", tIs<8>}, {"toupper", cArray, "i", tCase<1>}, {"tolower", cArray, "i", tCase<0>}, {"toUpperCase", cArray, "i", tCase<1>}, {"toLowerCase", cArray, "i", tCase<0>},
    {"strchr", cChars, "sc", tFrom}, {"strstr", cChars, "ss", tFrom}, {"strrchr", cChars, "sc", tFromLast}, {"strcasecmp", cArray, "ss", tCompareLowered}};
struct TextMethod {
    const char* name;
    CType       gives;
    const char* takes;
    NativeFn    fn;
    bool        changes;  // the text itself
};
const TextMethod kTextMethods[] = {
    {"length", cArray, "", tLength, false}, {"charAt", cSChar, "i", nullptr, false}, {"indexOf", cArray, "c|i", tFind, false}, {"lastIndexOf", cArray, "c", tFindLast, false},
    {"substring", cString, "i|i", tPart, false}, {"toInt", cI32, "", tToInt, false}, {"toFloat", cF32, "", tToFloat, false}, {"toDouble", cF64, "", tToFloat, false},
    {"equals", cBool, "s", tEquals, false}, {"equalsIgnoreCase", cBool, "s", tEqualsLowered, false}, {"compareTo", cArray, "s", tCompare, false}, {"startsWith", cBool, "s", tStarts, false},
    {"endsWith", cBool, "s", tEnds, false}, {"isEmpty", cBool, "", tEmpty, false}, {"c_str", cChars, "", tSame, false}, {"trim", cString, "", tTrim, true},
    {"toUpperCase", cString, "", tUpper, true}, {"toLowerCase", cString, "", tLower, true}, {"replace", cString, "cc", tReplace, true}, {"remove", cString, "i|i", tRemove, true},
    {"toCharArray", cVoid, "bu|u", tToArray, false}, {"getBytes", cVoid, "au|u", tToArray, false}, {"setCharAt", cString, "ii", tPut, true}, {"concat", cString, "*", tJoin, true}, {"reserve", cString, "i", tSame, false}};
struct ThingMethod {
    CType       of;
    const char* name;
    CType       gives;
    const char* takes;
};
const ThingMethod kThingMethods[] = {
    {cServo, "attach", cArray, "i|ii"}, {cServo, "write", cVoid, "i"}, {cServo, "writeMicroseconds", cVoid, "i"}, {cServo, "read", cArray, ""}, {cServo, "detach", cVoid, ""}, {cServo, "attached", cBool, ""},
    {cSerial, "begin", cVoid, "u|uii"}, {cSerial, "print", cArray, "|*i"}, {cSerial, "println", cArray, "|*i"}, {cSerial, "write", cArray, "*"}, {cSerial, "available", cArray, ""}, {cSerial, "read", cArray, ""},
    {cSerial, "readBytes", cArray, "au"}, {cSerial, "readBytesUntil", cArray, "iau"}, {cSerial, "peek", cArray, ""}, {cSerial, "readString", cString, ""}, {cSerial, "readStringUntil", cString, "i"}, {cSerial, "parseInt", cI32, ""}, {cSerial, "parseFloat", cF32, ""},
    {cSerial, "flush", cVoid, ""}, {cSerial, "setTimeout", cVoid, "u"}, {cSerial, "end", cVoid, ""}, {cSerial, "printf", cVoid, "s"},
    {cSerial, "getTimeout", cU32, ""}, {cSerial, "find", cBool, "s"}, {cSerial, "availableForWrite", cArray, ""}, {cSerial, "setRxBufferSize", cVoid, "u"}, {cSerial, "setTxBufferSize", cVoid, "u"}, {cSerial, "setDebugOutput", cVoid, "i"}};

const struct {
    const char* name;
    double      number;
    CType       type;  // cArray: int
} kConstants[] = {{"HIGH", 1, cArray}, {"LOW", 0, cArray}, {"INPUT", 0, cArray}, {"OUTPUT", 1, cArray}, {"INPUT_PULLUP", 2, cArray}, {"INPUT_PULLDOWN", 3, cArray}, {"CHANGE", 1, cArray}, {"FALLING", 2, cArray},
                  {"RISING", 3, cArray}, {"true", 1, cBool}, {"false", 0, cBool}, {"PI", 3.1415926535897932, cF64}, {"HALF_PI", 1.5707963267948966, cF64}, {"TWO_PI", 6.283185307179586, cF64},
                  {"DEG_TO_RAD", 0.017453292519943295, cF64}, {"RAD_TO_DEG", 57.29577951308232, cF64}, {"HEX", 16, cArray}, {"DEC", 10, cArray}, {"OCT", 8, cArray}, {"BIN", 2, cArray},
                  {"DEFAULT", 1, cArray}, {"INTERNAL", 3, cArray}, {"EXTERNAL", 0, cArray}, {"LSBFIRST", 0, cArray}, {"MSBFIRST", 1, cArray},
                  // How a serial port frames a byte (serial.cpp): 8 bits, no parity, 1 stop bit ...
                  {"SERIAL_8N1", 0x108, cArray}, {"SERIAL_8N2", 0x208, cArray}, {"SERIAL_8E1", 0x128, cArray}, {"SERIAL_8E2", 0x228, cArray}, {"SERIAL_8O1", 0x118, cArray}, {"SERIAL_8O2", 0x218, cArray},
                  {"SERIAL_7N1", 0x107, cArray}, {"SERIAL_7N2", 0x207, cArray}, {"SERIAL_7E1", 0x127, cArray}, {"SERIAL_7E2", 0x227, cArray}, {"SERIAL_7O1", 0x117, cArray}, {"SERIAL_7O2", 0x217, cArray},
                  {"SERIAL_6N1", 0x106, cArray}, {"SERIAL_5N1", 0x105, cArray},
                  {"NAN", std::numeric_limits<double>::quiet_NaN(), cF64}, {"INFINITY", std::numeric_limits<double>::infinity(), cF64}, {"EULER", 2.718281828459045, cF64}, {"M_E", 2.718281828459045, cF64},
                  {"M_PI", 3.141592653589793, cF64}, {"M_PI_2", 1.5707963267948966, cF64}, {"M_PI_4", 0.7853981633974483, cF64}, {"M_1_PI", 0.3183098861837907, cF64}, {"M_2_PI", 0.6366197723675814, cF64},
                  {"M_SQRT2", 1.4142135623730951, cF64}, {"M_SQRT1_2", 0.7071067811865476, cF64}, {"M_LN2", 0.6931471805599453, cF64}, {"M_LN10", 2.302585092994046, cF64}, {"M_LOG2E", 1.4426950408889634, cF64},
                  {"M_LOG10E", 0.4342944819032518, cF64}, {"FLT_MAX", 3.4028234663852886e38, cF64}, {"FLT_MIN", 1.1754943508222875e-38, cF64}, {"FLT_EPSILON", 1.1920928955078125e-7, cF64}};
// The numbers that a type can hold, on an AVR and on the others.
const struct Limit {
    const char* name;
    long long   avr, other;
    CType       avrType, otherType;  // cArray: int
} kLimits[] = {{"CHAR_BIT", 8, 8, cArray, cArray}, {"CHAR_MIN", -128, 0, cArray, cArray}, {"CHAR_MAX", 127, 255, cArray, cArray}, {"SCHAR_MIN", -128, -128, cArray, cArray}, {"SCHAR_MAX", 127, 127, cArray, cArray},
               {"UCHAR_MAX", 255, 255, cArray, cArray}, {"INT8_MIN", -128, -128, cArray, cArray}, {"INT8_MAX", 127, 127, cArray, cArray}, {"UINT8_MAX", 255, 255, cArray, cArray},
               {"SHRT_MIN", -32768, -32768, cArray, cArray}, {"SHRT_MAX", 32767, 32767, cArray, cArray}, {"USHRT_MAX", 65535, 65535, cU16, cArray}, {"INT16_MIN", -32768, -32768, cArray, cArray},
               {"INT16_MAX", 32767, 32767, cArray, cArray}, {"UINT16_MAX", 65535, 65535, cU16, cArray}, {"INT_MIN", -32768, -2147483648ll, cArray, cArray}, {"INT_MAX", 32767, 2147483647, cArray, cArray},
               {"UINT_MAX", 65535, 4294967295ll, cU16, cU32}, {"INT32_MIN", -2147483648ll, -2147483648ll, cI32, cI32}, {"INT32_MAX", 2147483647, 2147483647, cI32, cI32}, {"UINT32_MAX", 4294967295ll, 4294967295ll, cU32, cU32},
               {"LONG_MIN", -2147483648ll, -2147483648ll, cI32, cI32}, {"LONG_MAX", 2147483647, 2147483647, cI32, cI32}, {"ULONG_MAX", 4294967295ll, 4294967295ll, cU32, cU32},
               {"INT64_MAX", 9223372036854775807ll, 9223372036854775807ll, cI64, cI64}, {"LLONG_MAX", 9223372036854775807ll, 9223372036854775807ll, cI64, cI64}, {"RAND_MAX", 32767, 2147483647, cArray, cArray}};
// Words of one kind of board.
const struct {
    const char* name;
    int         number, where;
} kBoardWords[] = {{"ADC_0db", 0, OnEsp}, {"ADC_2_5db", 1, OnEsp}, {"ADC_6db", 2, OnEsp}, {"ADC_11db", 3, OnEsp}, {"ADC_ATTENDB_MAX", 3, OnEsp}, {"NOTE_C", 0, OnEsp}, {"NOTE_Cs", 1, OnEsp}, {"NOTE_D", 2, OnEsp},
                   {"NOTE_Eb", 3, OnEsp}, {"NOTE_E", 4, OnEsp}, {"NOTE_F", 5, OnEsp}, {"NOTE_Fs", 6, OnEsp}, {"NOTE_G", 7, OnEsp}, {"NOTE_Gs", 8, OnEsp}, {"NOTE_A", 9, OnEsp}, {"NOTE_Bb", 10, OnEsp},
                   {"NOTE_B", 11, OnEsp}, {"WDTO_15MS", 0, OnAvr}, {"WDTO_30MS", 1, OnAvr}, {"WDTO_60MS", 2, OnAvr}, {"WDTO_120MS", 3, OnAvr}, {"WDTO_250MS", 4, OnAvr}, {"WDTO_500MS", 5, OnAvr},
                   {"WDTO_1S", 6, OnAvr}, {"WDTO_2S", 7, OnAvr}, {"WDTO_4S", 8, OnAvr}, {"WDTO_8S", 9, OnAvr}};
// PORTB, DDRB, PINB ...: 3 * port + 0 PIN, 1 DDR, 2 PORT (gadgets.cpp); PB5, PORTB5, DDB5, PINB5: a bit; -1: neither
int registerOf(const std::string& n, bool bit) {
    static const char* const kWays[] = {"PIN", "DDR", "PORT"}, * const kBits[] = {"PIN", "DD", "PORT", "P"};
    const std::string        stem = bit && !n.empty() && n.back() >= '0' && n.back() <= '7' ? n.substr(0, n.size() - 1) : n;
    if (bit == (stem.size() == n.size())) return -1;
    for (int port = 0; port < 3; ++port) {
        const char letter = static_cast<char>('B' + port);
        if (bit)
            for (const char* k : kBits) {
                if (stem == std::string(k) + letter) return n.back() - '0';
            }
        else
            for (int k = 0; k < 3; ++k)
                if (stem == std::string(kWays[k]) + letter) return 3 * port + k;
    }
    return -1;
}

// ---- The translator ----------------------------------------------------------------------------------------------------------------------------
class Translator {
public:
    Translator(Machine& m, std::vector<Token> t, Reader& r) : m_(m), t_(std::move(t)), includes_(std::move(r.includes)), books_(std::move(r.books)) {
        int_    = m.pace.intBits == 16 ? cI16 : cI32;
        double_ = m.pace.intBits == 16 ? cF32 : cF64;  // an AVR's double is a float
        char_   = m.pace.intBits == 16 ? cSChar : cUChar;
        where_  = m.pace.intBits == 16 ? OnAvr : std::strcmp(m.pace.board, "ESP32") == 0 ? OnEsp : OnPico;
    }
    void program() {
        scopes_.emplace_back();
        // Is an array of numbers seen as one of another type anywhere, (uint8_t*)letters? Then each element is taken for what the reader says it is.
        for (size_t k = 1; k + 1 < t_.size() && !mixed_; ++k) mixed_ = sign(t_[k], "*") && t_[k - 1].kind == Tok::Name && (sign(t_[k + 1], ")") || sign(t_[k + 1], ">")) && !t_[k].book;
        for (const Book* b : books_) mixed_ = mixed_ || std::strcmp(b->name, "TensorFlowLite.h") == 0;  // (data.uint8 and data.int8 are the same bytes)
        for (size_t k = 0; k + 3 < t_.size(); ++k) {  // char* that lead to memory of their own: p = (char*)malloc(20), p = new char[20]
            if (t_[k].kind != Tok::Name || !sign(t_[k + 1], "=")) continue;
            const bool   cast = sign(t_[k + 2], "(") && k + 6 < t_.size() && t_[k + 3].text == "char" && sign(t_[k + 4], "*") && sign(t_[k + 5], ")");
            const Token& what = t_[cast ? k + 6 : k + 2];
            if (cast ? what.text.find("alloc") != std::string::npos : what.text == "new" && t_[k + 3].text == "char") roomy_.insert(t_[k].text);
        }
        signatures();
        addresses();
        m_.program.code.resize(1 + functions_.size());
        Code start;
        start.name = "the beginning";
        code_      = &start;
        for (const Book* b : books_) {
            ScriptError error;
            if (!compileBook(*b, m_, error)) throw Oops{1, error.text};
            emit(oImport, m_.name(b->name)), emit(oPop);
        }
        native(nSerial, 0), emit(oSetGlobal, m_.name("Serial"));
        i_ = 0;
        while (now().kind != Tok::End) {
            if (take(";")) continue;
            if (word("extern") && !ahead().book && isType(ahead())) {
                announce();
                continue;
            }
            if (const auto d = done_.find(i_); d != done_.end()) {
                for (const Shape::Field& x : d->second.shared) value(*empty(x.type, x.line)), emit(oSetGlobal, x.id);
                for (int f : d->second.functions) body(functions_[static_cast<size_t>(f)]);
                i_ = d->second.end;
                continue;
            }
            declaration(true);
        }
        for (const char* must : {"setup", "loop"})
            if (!find(must)) throw Oops{1, std::string("a sketch needs a function 'void ") + must + "()'"};
        code_ = &start;
        line_ = find("setup")->line;
        if (where_ == OnPico && (find("setup1") || find("loop1"))) {
            second_ = static_cast<int>(m_.program.code.size());
            m_.program.code.emplace_back();
            constant(Value::of(static_cast<Object*>(m_.make<Func>(second_)))), native(nSecond, 1), emit(oPop);
        }
        emit(oCallFn, find("setup")->code), emit(oPop);
        const int again = next();
        line_           = find("loop")->line;
        emit(oCallFn, find("loop")->code), emit(oPop);
        if (const Function* f = find("serialEvent")) {  // it is called between two rounds if something has come in
            emit(oGlobal, m_.name("Serial")), emit(oCallAttr, 0, m_.name("available")), emit(oIfFalse, again);
            emit(oCallFn, f->code), emit(oPop);
        }
        emit(oJump, again);
        start.locals          = locals_;
        m_.program.code[0]    = std::move(start);
        if (int second = second_; second > 0) {  // setup1() and loop1() run beside the others, on a Pico's second core
            Code other;
            other.name = "the second core";
            code_      = &other;
            for (const char* k : {"setup1", "loop1"}) {
                const Function* f = find(k);
                if (!f) continue;
                line_         = f->line;
                const int top = next();
                emit(oCallFn, f->code), emit(oPop);
                if (std::strcmp(k, "loop1") == 0) emit(oJump, top);
            }
            constant(Value::of(0)), emit(oReturn);
            m_.program.code[static_cast<size_t>(second)] = std::move(other);
        }
    }

private:
    // ---- Reading
    const Token& now() const { return t_[i_]; }
    const Token& ahead(size_t k = 1) const { return t_[std::min(i_ + k, t_.size() - 1)]; }
    const Token& tok(size_t k) const { return t_[std::min(k, t_.size() - 1)]; }
    static bool  sign(const Token& t, const char* s) { return t.kind == Tok::Sign && t.text == s; }
    bool at(const char* s) const { return now().kind == Tok::Sign && now().text == s; }
    bool word(const char* s) const { return now().kind == Tok::Name && now().text == s; }
    bool take(const char* s) { return at(s) ? ++i_, true : false; }
    bool takeWord(const char* s) { return word(s) ? ++i_, true : false; }
    [[noreturn]] void wrong(const std::string& why) const { throw Oops{now().line, why}; }
    std::string here() const {
        return now().kind == Tok::End ? "the end of the program" : now().kind == Tok::Text ? "a text" : now().kind == Tok::Char ? "a character" : "'" + now().text + "'";
    }
    void need(const char* s, const std::string& after) {
        if (take(s)) return;
        const int last = i_ > 0 ? t_[i_ - 1].line : 1;
        throw Oops{now().line > last ? last : now().line, std::string("a '") + s + "' is missing " + after + (now().line > last ? "" : "; there is " + here() + " instead")};
    }
    std::string name() {
        static const std::set<std::string> kWords = {"if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue", "return", "const", "static", "struct", "class", "enum", "int", "void",
                                                     "new", "delete", "this", "nullptr", "operator", "typedef", "template", "virtual", "public", "private", "protected"};
        if (now().kind != Tok::Name) wrong("a name is missing; there is " + here() + " instead");
        if (kWords.count(now().text)) wrong("'" + now().text + "' is a word of C++'s own and cannot be a name");
        return t_[i_++].text;
    }

    // ---- Types
    Shape* shapeNamed(const std::string& s) const {
        const auto it = shapes_.find(s);
        return it == shapes_.end() ? nullptr : it->second.get();
    }
    const CType* enumNamed(const std::string& s) const {
        for (const Shape* c = inside_; c; c = c->base)
            if (const auto it = enums_.find(c->name + "::" + s); it != enums_.end()) return &it->second;
        const auto it = enums_.find(s);
        return it == enums_.end() ? nullptr : &it->second;
    }
    bool isType(const Token& t) const {
        static const std::set<std::string> kTypes = {"void", "bool", "boolean", "char", "byte", "int", "word", "short", "long", "float", "double", "String", "size_t", "intptr_t", "uintptr_t", "unsigned", "signed", "const",
                                                     "constexpr", "static", "volatile", "uint8_t", "int8_t", "uint16_t", "int16_t", "uint32_t", "int32_t", "uint64_t", "int64_t", "Servo", "auto", "PROGMEM",
                                                     "__FlashStringHelper", "time_t"};
        return t.kind == Tok::Name && (kTypes.count(t.text) || enumNamed(t.text) || shapes_.count(t.text) || typedefs_.count(t.text)) && !symbol(t.text);  // (a variable may hide a type)
    }
    // The variables whose address is taken somewhere: each lives in a box, so that whoever keeps the address has the variable itself.
    void addresses() {
        for (size_t k = 1; k + 1 < t_.size(); ++k) {
            if (t_[k].book || !sign(t_[k], "&") || t_[k + 1].kind != Tok::Name) continue;
            const Token& after = t_[std::min(k + 2, t_.size() - 1)];
            if (sign(after, "[") || sign(after, "(") || sign(after, ".") || sign(after, "->") || sign(after, "::")) continue;
            size_t was     = k - 1;
            bool   operand = t_[was].kind != Tok::Sign ? t_[was].text != "return" : sign(t_[was], "]");  // a & b
            if (sign(t_[was], ")")) {  // (void*)&x, or (a + b) & x?
                for (int open = 0; was > 0; --was)
                    if (sign(t_[was], ")")) ++open;
                    else if (sign(t_[was], "(") && --open == 0) break;
                operand = !isType(t_[was + 1]);
            }
            if (!operand) addressed_.insert(t_[k + 1].text);
        }
    }
    bool inBox(const std::string& n, const Type& t) const { return t.number() && !t.ref && addressed_.count(n) != 0; }
    // Class::Type
    const CType* within(size_t k) const {
        if (t_[k].kind != Tok::Name || !sign(tok(k + 1), "::") || tok(k + 2).kind != Tok::Name) return nullptr;
        const auto it = enums_.find(t_[k].text + "::" + tok(k + 2).text);
        return it == enums_.end() ? nullptr : &it->second;
    }
    bool nested(size_t k) const {  // the name of a class in a class
        return sign(tok(k + 1), "::") && shapes_.count(t_[k].text) && (shapes_.count(tok(k + 2).text) || typedefs_.count(tok(k + 2).text)) && !sign(tok(k + 3), "(");
    }
    // Where the type ends that begins at k; k: none does.
    size_t pastType(size_t k) const {
        bool named = false;  // (after a name of its own there is no other one: 'Button b')
        for (;; ++k) {
            const Token& t = tok(k);
            if (t.kind != Tok::Name) return k;
            if ((t.text == "struct" || t.text == "class" || t.text == "enum") && tok(k + 1).kind == Tok::Name && isType(tok(k + 1)) && !sign(tok(k + 2), "{")) continue;
            if (!isType(t)) return k;
            const bool own = shapes_.count(t.text) || typedefs_.count(t.text) || enumNamed(t.text);
            if (own && named) return k;
            if (own && sign(tok(k + 1), "::")) {
                if (!within(k) && !nested(k)) return k;
                k += 2;
            }
            named = named || own;
        }
    }
    bool isEnum() const { return word("enum") && (sign(ahead(), "{") || ahead().text == "class" || sign(ahead(2), "{") || sign(ahead(2), ":")); }
    bool isShape() const { return (word("struct") || word("class")) && (sign(ahead(), "{") || sign(ahead(2), "{") || sign(ahead(2), ":") || sign(ahead(2), ";")); }
    // Does a declaration begin here, and not an expression?
    bool declares() const {
        if (isEnum() || isShape() || word("extern")) return true;
        const size_t k = pastType(i_);
        if (k == i_) return false;
        const Token& t = tok(k);
        if (sign(t, "(")) return sign(tok(k + 1), "*") && tok(k + 2).kind == Tok::Name && (sign(tok(k + 3), ")") || sign(tok(k + 3), "["));  // void (*what)()
        return !(sign(t, "::") || sign(t, "{") || sign(t, "."));
    }
    Type type(bool* still = nullptr) {  // still: 'static' was found
        Type t;
        int  longs = 0, sign_ = 0;
        bool known = false, isInt = false, isChar = false, isShort = false;
        for (; now().kind == Tok::Name; ++i_) {
            const std::string& s = now().text;
            CType              base = cVoid;
            if (s == "const" || s == "constexpr") {
                t.fixed = true;
                continue;
            }
            if (s == "volatile" || s == "PROGMEM") continue;
            if (s == "static") {
                if (still) *still = true;
                continue;
            }
            if (s == "unsigned" || s == "signed") {
                sign_ = s == "unsigned" ? 1 : -1;
                continue;
            }
            if (s == "long" && !known) {
                ++longs;
                continue;
            }
            if (s == "short" && !known) {
                isShort = true;
                continue;
            }
            if ((s == "struct" || s == "class" || s == "enum") && !known && isType(ahead())) continue;
            if (known || !isType(now())) break;
            if (nested(i_)) {
                ++i_;
                continue;
            }
            known = true;
            if (const CType* e = within(i_)) {
                t.base = *e, i_ += 2;
                continue;
            }
            if (const auto d = typedefs_.find(s); d != typedefs_.end()) {
                const bool fixed = t.fixed;
                t       = d->second;
                t.fixed = t.fixed || fixed;
                continue;
            }
            if (s == "int") isInt = true;
            else if (s == "char" || s == "__FlashStringHelper") isChar = true;
            else if (const CType* e = enumNamed(s)) base = *e;
            else if (const Shape* c = shapeNamed(s)) base = cThing, t.cls = c;
            else if (s == "bool" || s == "boolean") base = cBool;
            else if (s == "byte" || s == "uint8_t") base = cU8;
            else if (s == "int8_t") base = cI8;
            else if (s == "word") base = unsignedOf(int_);
            else if (s == "size_t" || s == "uintptr_t") base = unsignedOf(int_);
            else if (s == "intptr_t") base = int_;
            else if (s == "int16_t") base = cI16;
            else if (s == "uint16_t") base = cU16;
            else if (s == "int32_t") base = cI32;
            else if (s == "uint32_t" || s == "time_t") base = cU32;
            else if (s == "int64_t") base = cI64;
            else if (s == "uint64_t") base = cU64;
            else if (s == "float") base = cF32;
            else if (s == "double") base = double_;
            else if (s == "String") base = cString;
            else if (s == "auto") base = cArray;
            else if (s == "Servo") {
                if (!includes_.count("Servo.h") && !includes_.count("ESP32Servo.h")) wrong("the program needs #include <Servo.h> for a Servo");
                base = cServo;
            }
            t.base = base;
        }
        if (isChar) t.base = sign_ == 1 ? cU8 : sign_ ? cI8 : char_;
        else if (longs > 0) t.base = longs > 1 ? (sign_ == 1 ? cU64 : cI64) : sign_ == 1 ? cU32 : cI32;
        else if (isShort) t.base = sign_ == 1 ? cU16 : cI16;
        else if (isInt || (!known && sign_ != 0)) t.base = sign_ == 1 ? unsignedOf(int_) : int_;
        else if (!known) wrong("a type is missing (int, float, bool ...); there is " + here() + " instead");
        return t;
    }
    static CType unsignedOf(CType t) { return t == cI8 ? cU8 : t == cI16 ? cU16 : t == cI32 ? cU32 : t == cI64 ? cU64 : t; }
    // Stars, brackets: 'const char* name', 'int name[4]'. The name has been read when it returns. An array that a function takes ('int name[]',
    // 'int* name') is that of its caller; a const char* is a text.
    std::string declarator(Type& t, bool parameter = false) {
        if (at("(") && sign(ahead(), "*")) {  // void (*name)(int)
            i_ += 2;
            Type              f;
            const std::string n = (parameter || at(")")) && now().kind != Tok::Name ? "" : name();
            f.base = cCall, f.gives = std::make_shared<Type>(t);
            dimensions(f);
            need(")", "after the name of a pointer to a function");
            need("(", "before what the function takes: void (*name)(int)");
            f.takes = std::make_shared<std::vector<Type>>();
            if (word("void") && sign(ahead(), ")")) ++i_;
            while (!at(")")) {
                Type p = type();
                if (!at(",") && !at(")")) declarator(p, true);
                f.takes->push_back(p);
                if (!take(",")) break;
            }
            need(")", "after what the function takes");
            t = f;
            return n;
        }
        const bool points = take("*"), twice = points && now().book && take("*");  // (a library gives back an array there)
        if (points) {
            if (at("*")) wrong("pointers to pointers are not supported here");
            if (t.array()) wrong("pointers to arrays are not supported here");
            if (t.held()) t.pointer = true, t.fixed = false;  // (const Thing* p: what it leads to is const, not p)
            else if (isCharacter(t.base) && (t.fixed || !parameter) && (t.fixed || !roomy_.count(now().text))) t.base = cChars, t.fixed = false;
            else if (t.base == cString) wrong("a pointer to a String is not supported here; a function can change a String& that it is given");
        }
        while (takeWord("const")) t.fixed = t.fixed || t.pointer;
        if (take("&") && !t.fixed) t.ref = true;  // (what cannot be changed is as good as a copy)
        const std::string n = parameter && now().kind != Tok::Name ? "" : name();
        starred_ = points;
        if (points && t.base != cChars && !t.pointer) t.dims.push_back(-1);
        if (twice) t.ref = true;
        dimensions(t);
        if (parameter && t.fixed && t.chars()) t.base = cChars, t.fixed = false, t.dims.clear();
        while (takeWord("PROGMEM")) {}
        return n;
    }
    void dimensions(Type& t) {
        std::vector<int> d;
        while (take("[")) {
            if (take("]")) {
                d.push_back(-1);
                continue;
            }
            const int  l = now().line;
            Ptr        e = assignment();
            Value      v;
            if (!constant(*e, v) || v.t == Value::tFloat) throw Oops{l, "the length of an array must be a whole number that is known beforehand (a const int, or a number)"};
            if (v.i < 1 || v.i > kLongest) throw Oops{l, "an array cannot have this length: " + std::to_string(v.i)};
            d.push_back(static_cast<int>(v.i));
            need("]", "after the length of the array");
        }
        t.dims.insert(t.dims.begin(), d.begin(), d.end());  // (typedef int Row[3]; Row rows[2];)
        double all = 1.0;
        for (int k : t.dims) all *= std::max(1, k);
        if (all > kLongest || t.dims.size() > 8) wrong("an array cannot have so many " + std::string(all > kLongest ? "elements" : "dimensions"));
    }

    // ---- The first time through: which functions and classes are there?
    size_t closing(size_t k) const {  // the bracket that closes the one at k
        const std::string open = t_[k].text, close = open == "(" ? ")" : open == "{" ? "}" : "]";
        int               n = 0;
        for (size_t j = k; j < t_.size(); ++j) {
            if (t_[j].kind != Tok::Sign) continue;
            if (t_[j].text == open) ++n;
            if (t_[j].text == close && --n == 0) return j;
        }
        throw Oops{t_[k].line, "this '" + open + "' is never closed"};
    }
    void past(const char* s) {  // over all that stands before the next such sign, and over it
        const int l = now().line;
        while (now().kind != Tok::End && !at(s)) {
            if (at("(") || at("{") || at("[")) i_ = closing(i_);
            ++i_;
        }
        if (now().kind == Tok::End) throw Oops{l, "this is not finished: is a ';' missing, or a function's type (void)?"};
        ++i_;
    }
    bool isFunction(const Shape* in = nullptr) const {  // type name ( ... ) {
        size_t k = pastType(i_);
        if (in && t_[i_].text == in->name && sign(tok(i_ + 1), "(")) return true;  // a constructor
        if (!in && t_[i_].kind == Tok::Name && sign(tok(i_ + 1), "::") && shapeNamed(t_[i_].text) && (tok(i_ + 2).text == t_[i_].text || sign(tok(i_ + 2), "~"))) return true;
        while (k > i_ && (sign(tok(k), "*") || sign(tok(k), "&") || tok(k).text == "const")) ++k;
        if (in && tok(k).text == "operator") return true;
        if (k == i_ || tok(k).kind != Tok::Name) return false;
        if (!in && sign(tok(k + 1), "::")) return shapeNamed(tok(k).text) && (sign(tok(k + 3), "(") || tok(k + 2).text == "operator");  // void Button::update() {
        if (tok(k).text == "operator") return true;
        if (!sign(tok(k + 1), "(")) return false;
        const size_t end = closing(k + 1);
        if (in || sign(tok(k + 2), "...")) return true;
        if (sign(tok(end + 1), "{") || end == k + 2) return sign(tok(end + 1), "{") || sign(tok(end + 1), ";");
        // Parameters begin with a type. Type::kValue and Type(3) are values: this is an object that is made of them.
        const size_t past = pastType(k + 2);
        return sign(tok(end + 1), ";") && past != k + 2 && !sign(tok(past), "::") && !sign(tok(past), "{") && !sign(tok(past), ".") && !(sign(tok(past), "(") && !sign(tok(past + 1), "*"));
    }
    void stars(Type& t) {  // of what a function gives back
        if (take("*")) {
            if (at("*")) wrong("pointers to pointers are not supported here");
            if (t.held()) t.pointer = true;
            else if (isCharacter(t.base)) t.base = cChars, t.fixed = false;
            else t.dims.push_back(-1);
        }
        while (takeWord("const")) {}
        if (take("&") && t.held()) t.ref = true;
    }
    // 'type name(parameters)' and the words behind it; its contents are not read yet. in: the class around it.
    Function head(const Shape* in) {
        Function f;
        f.line = now().line;
        const bool within_ = in != nullptr;
        if (sign(ahead(), within_ ? "(" : "::") && now().kind == Tok::Name && (within_ || ahead(2).text == now().text || sign(ahead(2), "~"))) {
            f.makes = true;
            if (!within_) in = shapeNamed(now().text), i_ += 2;
        } else if (word("operator")) {
            f.gives = plain(cBool);
        } else {
            f.gives = type();
            stars(f.gives);
            if (!within_ && sign(ahead(), "::")) {
                in = shapeNamed(now().text);
                if (!in) wrong("the class '" + now().text + "' is not known");
                i_ += 2;
            }
        }
        const Shape* was = inside_;
        inside_          = in;
        f.cls            = in;
        if (take("~")) f.name = "~" + name();
        else if (takeWord("operator")) {
            f.name = "operator";
            if (at("(") || at("[")) f.name += now().text + (at("(") ? ")" : "]"), i_ += 2;
            else if (now().kind == Tok::Name) f.name += " " + now().text, type();
            else f.name += t_[i_++].text;
        } else {
            f.name = name();
        }
        if (!at("(")) wrong("the parameters of the function are missing: " + f.name + "()");
        const size_t end = closing(i_);
        ++i_;
        while (i_ < end) {
            if (word("void") && sign(ahead(), ")")) {
                ++i_;
                break;
            }
            if (take("...")) {
                f.shows = true;
                break;
            }
            if (now().book && (word("anything") || (word("const") && ahead().text == "anything"))) {  // T& value
                f.raw = word("const") ? 1 : 2;
                break;
            }
            Type        t = type();
            std::string n;
            if (now().kind == Tok::Name || at("*") || at("&") || at("[") || at("(")) n = declarator(t, true);
            f.takes.push_back(t), f.names.push_back(n);
            f.otherwise.push_back(take("=") ? to(ternary(), t) : nullptr);
            if (i_ < end) need(",", "between the parameters");
        }
        i_ = end + 1;
        while (word("const") || word("override") || word("final") || word("noexcept")) ++i_;
        inside_ = was;
        return f;
    }
    // Its contents: skipped, but we know where they are. False: it is only announced.
    bool contents(Function& f) {
        if (take(";")) return false;
        if (take("=")) {  // = 0, = default, = delete
            f.pure = now().kind == Tok::Whole;
            ++i_;
            need(";", "after it");
            return false;
        }
        if (f.makes && take(":")) {
            f.init = i_;
            do {
                name();
                if (!at("(") && !at("{")) wrong("behind the ':' of a constructor stands what its members begin with: name(value)");
                i_ = closing(i_) + 1;
            } while (take(","));
        }
        if (!at("{")) wrong("a '{' is missing: here the contents of '" + f.name + "' should begin");
        f.from = i_;
        i_     = closing(i_) + 1;
        return true;
    }
    int add(Function f) {
        f.code = static_cast<int>(functions_.size()) + 1;
        if (f.cls) {
            static const std::map<std::string, std::string> kPython = {{"operator+", "__add__"}, {"operator-", "__sub__"}, {"operator==", "__eq__"}, {"operator!=", "__ne__"}, {"operator<", "__lt__"},
                                                                       {"operator>", "__gt__"}, {"operator<=", "__le__"}, {"operator>=", "__ge__"}, {"operator bool", "__bool__"}, {"operator[]", "__getitem__"}};
            const auto it = kPython.find(f.name);
            f.as          = m_.name(it == kPython.end() ? f.name : it->second);
            if (!f.cls->foreign) {
                std::string all = "virtual " + f.name + "(";  // (whatever overrides it takes the same)
                for (const Type& t : f.takes) all += nameOf(t) + std::to_string(t.dims.size()) + ",";
                f.as = m_.name(all);
            }
            for (const Function& g : functions_)  // what overrides a virtual one is virtual too
                if (g.dynamic && g.as == f.as && f.cls->extends(g.cls)) f.dynamic = true;
        }
        functions_.push_back(std::move(f));
        return static_cast<int>(functions_.size()) - 1;
    }
    // What the program contains at one place, and where that ends.
    struct Done {
        std::vector<int>          functions;  // with contents
        std::vector<Shape::Field> shared;     // members that all objects of a class share: they begin with nothing
        size_t                    end = 0;
    };
    Type shape(Done& done) {  // struct Name { ... }
        const bool  open = word("struct");  // everything in it can be seen from outside
        const int   l    = now().line;
        const Book* book = now().book;
        ++i_;
        const std::string n = now().kind == Tok::Name ? name() : "a struct without a name " + std::to_string(l);
        std::unique_ptr<Shape>& own = shapes_[n];
        if (!own) own = std::make_unique<Shape>();
        Shape& c = *own;
        c.name = n, c.line = l, c.book = book, c.foreign = book && !open;
        Type t;
        t.base = cThing, t.cls = &c;
        if (at(";")) return t;  // only announced
        if (c.whole) throw Oops{l, "there are two classes with the name '" + n + "'"};
        if (take(":")) {
            while (takeWord("public") || takeWord("private") || takeWord("protected") || takeWord("virtual")) {}
            const int         k  = now().line;
            const std::string of = name();
            c.base               = shapeNamed(of);
            if (!c.base || !c.base->whole) throw Oops{k, "the class '" + of + "', which '" + n + "' extends, is not known"};
            if (c.base->foreign && !c.foreign) throw Oops{k, "a class of a library cannot be extended here"};
            if (at(",")) wrong("a class can only extend one other class here");
        }
        c.whole = true;
        if (!c.foreign) {
            Class* k = m_.make<Class>();
            c.made   = Value::of(static_cast<Object*>(k));
            k->name  = n;
            k->base  = c.base ? c.base->made : Value::none();
        }
        need("{", "before the members of '" + n + "'");
        const Shape* was = inside_;
        inside_          = &c;
        for (bool hidden = !open; !at("}");) {
            if (now().kind == Tok::End) throw Oops{l, "this '{' is never closed"};
            if (take(";")) continue;
            if ((word("public") || word("private") || word("protected")) && sign(ahead(), ":")) {
                hidden = !word("public"), i_ += 2;
                continue;
            }
            if (isEnum() || isShape()) {
                const Type t2 = isEnum() ? plain(enumeration(&c)) : shape(done);
                if (!at(";")) fields(c, t2, hidden, false, done);  // struct { ... } name;
                continue;
            }
            if (word("using") || word("typedef")) {
                renaming(&c, done);
                continue;
            }
            if (word("template")) wrong("templates are not supported here");
            if (takeWord("friend")) {  // (whom it lets see its private members does not matter here)
                while (!at(";") && !at("{") && now().kind != Tok::End) i_ = at("(") ? closing(i_) + 1 : i_ + 1;
                if (at("{")) wrong("write this function outside of the class");
                continue;
            }
            member(c, hidden, done);
        }
        ++i_;
        inside_ = was;
        const bool makes = std::any_of(functions_.begin(), functions_.end(), [&](const Function& f) { return f.cls == &c && f.makes; });
        if (!makes && !c.foreign) {
            Function f;
            f.name = n, f.line = l, f.cls = &c, f.makes = f.itself = true;
            done.functions.push_back(add(std::move(f)));
        }
        return t;
    }
    void member(Shape& c, bool hidden, Done& done) {
        bool still = false, dynamic = false;
        for (;; ++i_) {
            if (word("static")) still = true;
            else if (word("virtual")) dynamic = true;
            else if (!word("inline") && !word("explicit")) break;
        }
        const int l = now().line;
        if (at("~")) {  // (no object is ever taken apart here: what its destructor would do is not done)
            ++i_, name(), i_ = closing(i_) + 1;
            while (word("override") || word("noexcept")) ++i_;
            Function f;
            contents(f);
            return;
        }
        if (isFunction(&c)) {
            Function f = head(&c);
            f.still = still, f.dynamic = dynamic, f.hidden = hidden;
            const bool written = contents(f);
            for (const Function& g : functions_)
                if (alike(f, g)) throw Oops{l, "'" + c.name + "' has two functions " + f.name + "() that take the same"};
            const int k = add(std::move(f));
            if (written) done.functions.push_back(k);
            const Function& g = functions_[static_cast<size_t>(k)];
            if (g.dynamic && !c.foreign) static_cast<Class*>(c.made.o)->attrs.emplace_back(g.as, Value::of(static_cast<Object*>(m_.make<Func>(g.code))));
            return;
        }
        const Type first = type(&still);
        fields(c, first, hidden, still, done);
    }
    void fields(Shape& c, const Type& first, bool hidden, bool still, Done& done) {
        const int l = now().line;
        do {
            Type              t = first;
            const std::string n = declarator(t);
            if (c.field(n) || c.named(n)) throw Oops{l, "'" + c.name + "' has two members '" + n + "'"};
            if (t.base == cVoid && !(t.dims.size() == 1 && t.dims[0] < 0)) throw Oops{l, "a variable cannot be void"};  // (a void* can)
            if (t.base == cThing && !t.pointer && !t.ref && t.cls == &c && !still) throw Oops{l, "an object cannot contain one of its own kind; a pointer to one it can: " + c.name + "* " + n};
            if (at(":")) wrong("members of a few bits are not supported here");
            if (t.ref && !t.held()) throw Oops{l, "a member that refers to a number or a text is not supported here"};
            if (still) {
                Symbol s;
                Value  v;
                s.type = t;
                if (take("=")) {
                    Ptr e = to(ternary(), t);
                    if (!t.fixed || !constant(*e, v)) throw Oops{l, "what all objects share gets its value outside of the class: int " + c.name + "::" + n + " = 0;"};
                    s.where = Symbol::Constant, s.value = v;
                } else {
                    s.where = Symbol::Global, s.at = m_.name(c.name + "::" + n);
                    done.shared.push_back({n, t, 0, hidden, s.at, l});
                }
                c.names[n] = s;
            } else {
                Shape::Field f{n, t, 0, hidden, m_.name(n), l};
                if (at("=") || at("{")) {
                    f.value = at("=") ? i_ + 1 : i_;
                    while (!at(",") && !at(";") && now().kind != Tok::End) i_ = at("(") || at("{") || at("[") ? closing(i_) + 1 : i_ + 1;
                }
                c.fields.push_back(f);
            }
        } while (take(","));
        need(";", "after '" + t_[i_ - 1].text + "'");
    }
    // typedef unsigned long Time; using Action = void (*)(int);
    void renaming(Shape* in, Done& done) {
        if (takeWord("using")) {
            if (word("namespace") || !sign(ahead(), "=")) return past(";");
            const std::string n = name();
            ++i_;
            Type t = type();
            if (at("(")) declarator(t);
            else stars(t);
            typedefs_[n] = t;
            return need(";", "after the type");
        }
        ++i_;
        Type t = isEnum() ? plain(enumeration(in)) : isShape() ? shape(done) : type();
        const std::string n = declarator(t);
        if (t.cls && t.cls->name.compare(0, 8, "a struct") == 0) shapeNamed(t.cls->name)->name = n;
        if (n != (t.cls ? t.cls->name : "") || !shapeNamed(n)) typedefs_[n] = t;
        need(";", "after the name of the type");
    }
    // const int kPin = 5; a number that is known at once.
    bool foretold() {
        const size_t back = i_;
        std::vector<std::pair<std::string, Symbol>> all;
        try {
            const Type first = type();
            bool       good  = first.fixed;
            do {
                Type              t = first;
                const std::string n = declarator(t);
                Symbol            s;
                good    = good && t.number() && !t.ref && take("=");
                s.where = Symbol::Constant, s.type = t;
                if (good) good = constant(*to(ternary(), t), s.value);
                all.emplace_back(n, s);
            } while (good && take(","));
            if (good && take(";")) {
                for (const auto& [n, s] : all) {
                    if (scopes_.back().count(n)) throw Oops{t_[back].line, "'" + n + "' is declared twice"};
                    scopes_.back()[n] = s;
                }
                return true;
            }
        } catch (const Oops&) {
        }
        i_ = back;
        return false;
    }
    void signatures() {
        int depth = 0;
        for (const Token& t : t_) {  // unbalanced brackets are found best before anything else
            if (t.kind != Tok::Sign) continue;
            if (t.text == "{") ++depth;
            if (t.text == "}" && --depth < 0) throw Oops{t.line, "there is one '}' more than '{'"};
        }
        std::vector<Function> announced;
        for (i_ = 0; now().kind != Tok::End;) {
            if (take(";")) continue;
            const size_t from = i_;
            const int    l    = now().line;
            Done         done;
            const auto   ended = [&] { done.end = i_, done_[from] = std::move(done); };
            if (word("template") || word("namespace")) wrong("'" + now().text + "' is not supported in sketches here");
            if (word("ISR") && ahead().text == "(") throw Oops{l, "the interrupts of the processor itself (ISR) are not simulated: attachInterrupt(), TimerOne.h and MsTimer2.h call a function for you"};
            if (isEnum() || isShape()) {
                Type t = isEnum() ? plain(enumeration()) : shape(done);
                ended();
                if (take(";")) continue;
                tails_[i_] = t;  // struct Point { ... } a, b;
                past(";");
                continue;
            }
            if (word("using") || word("typedef")) {
                renaming(nullptr, done);
                ended();
                continue;
            }
            if (takeWord("extern")) {
                if (now().book) {  // an object that a library has: Wire
                    Symbol s;
                    s.where = Symbol::Global, s.type = type();
                    const std::string n = name();
                    s.at                = m_.name(std::string(now().book->name) + ":" + n);
                    scopes_.back()[n]   = s;
                    need(";", "after the name");
                } else {
                    past(";");
                }
                ended();
                continue;
            }
            if (isFunction()) {
                Function   f       = head(nullptr);
                const bool written = contents(f);
                if (f.cls) {  // a method, written outside of its class
                    if (f.cls->foreign) throw Oops{l, "'" + f.cls->name + "' belongs to a library"};
                    const auto g = std::find_if(functions_.begin(), functions_.end(), [&](const Function& k) { return alike(k, f); });
                    if (f.name[0] != '~') {
                        if (g == functions_.end()) throw Oops{l, "the class '" + f.cls->name + "' does not say that it has such a function " + f.name + "()"};
                        if (g->from) throw Oops{l, f.cls->name + "::" + f.name + "() is written twice"};
                        g->names = f.names, g->from = f.from, g->init = f.init, g->line = f.line;
                        if (written) done.functions.push_back(static_cast<int>(g - functions_.begin()));
                    }
                } else if (!written && tok(from).book) {
                    f.book = tok(from).book;
                    add(std::move(f));
                } else if (!written) {
                    announced.push_back(std::move(f));  // (what may be left out is often said here)
                } else {
                    for (const Function& g : functions_)
                        if (alike(f, g)) throw Oops{l, "there are two functions with the name '" + f.name + "'"};
                    done.functions.push_back(add(std::move(f)));
                }
                ended();
                continue;
            }
            if ((word("const") || word("constexpr") || (word("static") && (ahead().text == "const" || ahead().text == "constexpr"))) && foretold()) {
                ended();
                continue;
            }
            past(";");
        }
        for (Function& a : announced)
            for (Function& f : functions_)
                for (size_t i = 0; alike(a, f) && i < a.otherwise.size(); ++i)
                    if (!f.otherwise[i]) f.otherwise[i] = std::move(a.otherwise[i]);
        for (const Function& f : functions_)
            if (f.dynamic && !f.pure && !f.from && !f.cls->foreign) throw Oops{f.line, unwritten(f)};
    }
    static std::string unwritten(const Function& f) {
        return "the function '" + f.name + "' is announced, but what it does is never written" + (f.cls ? ": " + f.cls->name + "::" + f.name + "(...) { ... }" : "");
    }
    Function* find(const std::string& s) {
        for (Function& f : functions_)
            if (f.name == s && !f.cls) return &f;
        return nullptr;
    }

    // ---- Instructions
    int emit(Op op, int a = 0, int b = 0, int x = 0, int n = 0) {
        code_->ins.push_back({op, static_cast<unsigned char>(x), static_cast<unsigned short>(n), a, b});
        code_->lines.push_back(line_);
        return static_cast<int>(code_->ins.size()) - 1;
    }
    int  next() const { return static_cast<int>(code_->ins.size()); }
    void land(int jump) { code_->ins[static_cast<size_t>(jump)].a = next(); }
    void constant(Value v) {
        m_.program.consts.push_back(std::move(v));
        emit(oConst, static_cast<int>(m_.program.consts.size()) - 1);
    }
    void native(NativeFn fn, int args) {
        m_.program.consts.push_back(Value::of(static_cast<Object*>(m_.make<Native>(fn, "function"))));
        emit(oNative, static_cast<int>(m_.program.consts.size()) - 1, args);
    }

    // ---- Expressions: making
    static Ptr make(Is is, int line, Type t, Ptr a = nullptr, Ptr b = nullptr, Ptr c = nullptr) {
        Ptr n(new Node{is, line, std::move(t), 0, 0, false, false, Value(), nullptr, "", {}});
        for (Ptr* k : {&a, &b, &c})
            if (*k) n->kids.push_back(std::move(*k));
        return measured(std::move(n));
    }
    static Type plain(CType t) {
        Type x;
        x.base = t;
        return x;
    }
    static Ptr number(Value v, CType t, int line) {
        Ptr n    = make(Is::Const, line, plain(t));
        n->value = std::move(v);
        return n;
    }
    // The value of an expression that is known beforehand.
    bool constant(const Node& n, Value& v) const {
        if (n.is == Is::Const) return v = n.value, n.type.number();
        if (n.is == Is::Cast) return constant(*n.kids[0], v) && (v = castTo(v, n.type.base, n.kids[0]->type.base == cU64), true);
        if (n.is == Is::Arith) {
            Value b;
            return constant(*n.kids[0], v) && constant(*n.kids[1], b) && arithmetic(n.a, n.type.base, v, b);
        }
        return false;
    }
    Ptr fold(Ptr n) const {
        Value v;
        if (n->is == Is::Const || !constant(*n, v)) return n;
        return number(v, n->type.base, n->line);
    }
    static Ptr none(int line) {  // nullptr
        Ptr n           = make(Is::Const, line, plain(cThing));
        n->value        = Value::none();
        n->type.pointer = true;
        return n;
    }
    static bool nowhere(const Node& n) { return n.is == Is::Const && n.type.base == cThing; }
    static bool points(const Type& t) { return t.pointer || (t.base == cCall && t.dims.empty()) || (t.dims.size() == 1 && t.dims[0] < 0); }
    static bool stream(const Shape* c) { return c && (c->name == "Stream" || c->name == "Print" || c->name == "HardwareSerial"); }  // Serial is one
    static bool hides(const Type& t) { return t.array() ? t.dims.size() == 1 && t.base != cVoid && t.base <= cF64 : (t.held() && t.pointer) || t.base == cChars; }  // to what a void* can lead
    // Gives a value another type, as an assignment does.
    Ptr to(Ptr n, const Type& t) {
        const int line = n->line;  // (n is given away below)
        if (n->is == Is::Braced) {
            const size_t back = i_;
            Type         k    = t;
            i_    = static_cast<size_t>(n->a);
            Ptr v = braces(k);
            i_    = back;
            return v;
        }
        if (nowhere(*n)) {
            if (t.text()) return literal("", line);  // (there is no text that is not there)
            if (n->b && t.number()) return number(t.broken() ? Value::of(0.0) : Value::of(0), t.base, line);
            if (!points(t)) throw Oops{line, "nullptr cannot be used where " + nameOf(t) + " is needed: only a pointer can lead nowhere"};
            n->type = t;
            return n;
        }
        if (t.text()) n = spelled(std::move(n));
        const Type from = n->type;
        if (t.chars() && from.base == cChars && from.dims.empty()) {  // f("abc"), and f takes a char array
            n       = call(tCells, cVoid, line, list(std::move(n)));
            n->type = t;
            return n;
        }
        if (t.thing() && t.pointer && from.base == cThing && from.dims.size() == 1 && !from.pointer && from.cls == t.cls) {  // Button* p = buttons;
            n->type = t;
            return n;
        }
        if (t.array() && t.base == cVoid && n->is == Is::Refer) {  // (its box goes back into the variable after the call)
            n->type = t;
            return n;
        }
        if (t.array() && t.base == cVoid && hides(from)) return call(nHide, cVoid, line, list(std::move(n), number(Value::of(from.array() ? static_cast<int>(from.base) : 0), int_, line)), t);
        if (t.array() || from.array()) {
            if (t.array() && from.array() && t.base == from.base && t.cls == from.cls && t.pointer == from.pointer && t.dims.size() == from.dims.size()) return n;
            if (t.array() && from.array()) throw Oops{line, nameOf(from) + " cannot be used where " + nameOf(t) + " is needed"};
            throw Oops{line, t.array() ? "an array is needed here" : "an array cannot be used as a single value: which element of it is meant? name[0] is the first"};
        }
        if (t.base == cCall || n->is == Is::Function || from.base == cCall) {
            if (t.base != cCall || (n->is != Is::Function && from.base != cCall)) throw Oops{line, t.base == cCall ? "the name of a function is needed here, without brackets" : "this is a function: is a pair of brackets missing after its name?"};
            if (n->is == Is::Function) n->type = t;
            return n;
        }
        if (from.base == cVoid) throw Oops{line, "this function gives back nothing (void)"};
        if (t.held() || from.held()) return object(std::move(n), t);
        if (t.base == from.base) return n;
        if (t.number() && from.number()) return fold(make(Is::Cast, line, plain(t.base), std::move(n)));
        if (t.text() && from.text()) {
            n->type.base = t.base;
            return n;
        }
        if (t.base == cString && from.number()) throw Oops{n->line, "a number does not become a text by itself: write String(...)"};
        if (t.number() && from.text()) throw Oops{n->line, "a text does not become a number by itself: write .toInt() or .toFloat()"};
        throw Oops{n->line, nameOf(from) + " cannot be used where " + nameOf(t) + " is needed"};
    }
    Ptr object(Ptr n, const Type& t) {  // one that becomes, or ceases to be, an object
        const Type from = n->type;
        const int  line = n->line;
        if (t.base == cThing && from.base == cSerial && stream(t.cls)) {
            if (t.pointer != from.pointer) throw Oops{line, t.pointer ? "a pointer is needed here: &Serial" : "a pointer is not needed here: Serial"};
            n->type = t;
            return n;
        }
        if (t.held() && from.base == t.base && (t.base != cThing || from.cls->extends(t.cls))) {
            if (t.pointer != from.pointer) {
                const std::string of = n->name.empty() ? "name" : n->name;
                throw Oops{line, t.pointer ? "a pointer to the object is needed here, not the object: &" + of : "the object itself is needed here, not a pointer to it: *" + of};
            }
            if (n->is == Is::Make && from.cls != t.cls) return make(Is::Cast, line, t, std::move(n));  // (it stays what it is)
            n->type.cls = t.cls;
            return n;
        }
        if (t.base == cThing && !t.pointer) {  // a class can say how it is made of something else
            const Function* any = nullptr;
            if (const Function* f = choose("", t.cls, {n.get()}, &any); f && !alike(f->takes[0], t)) return construct(t.cls, list(std::move(n)), line);
        }
        if (from.thing() && !from.pointer && t.base == cBool)
            if (Ptr r = operated("operator bool", n, nullptr, line)) return r;
        throw Oops{line, nameOf(from) + " cannot be used where " + nameOf(t) + " is needed"};
    }
    CType promoted(CType t) const { return t >= cF32 ? t : bytesOf(t) < bytesOf(int_) || t == cBool ? int_ : t; }
    CType common(CType a, CType b) const {
        a = promoted(a), b = promoted(b);
        if (a == b) return a;
        if (a >= cF32 || b >= cF32) return a == cF64 || b == cF64 ? cF64 : cF32;
        if (isUnsigned(a) == isUnsigned(b)) return bytesOf(a) > bytesOf(b) ? a : b;
        const CType u = isUnsigned(a) ? a : b, s = isUnsigned(a) ? b : a;
        return bytesOf(u) >= bytesOf(s) ? u : s;
    }
    static Ptr call(NativeFn fn, CType gives, int line, std::vector<Ptr> args) {
        Ptr n   = make(Is::Native, line, plain(gives));
        n->fn   = fn;
        n->kids = std::move(args);
        return measured(std::move(n));
    }
    static Ptr call(NativeFn fn, CType gives, int line, std::vector<Ptr> args, const Type& t) {
        Ptr n   = call(fn, gives, line, std::move(args));
        n->type = t;
        return n;
    }
    static std::vector<Ptr> list(Ptr a, Ptr b = nullptr, Ptr c = nullptr) {
        std::vector<Ptr> v;
        for (Ptr* k : {&a, &b, &c})
            if (*k) v.push_back(std::move(*k));
        return v;
    }
    // A char array is as good as a text wherever one is needed.
    static Ptr spelled(Ptr n) {
        if (!n->type.chars()) return n;
        const int l = n->line;
        return call(tSpelled, cChars, l, list(std::move(n)));
    }
    // Any value as a String.
    Ptr textOf(Ptr n) const {
        n = spelled(std::move(n));
        if (n->type.text()) {
            n->type.base = cString;
            return n;
        }
        if (!n->type.number()) throw Oops{n->line, nameOf(n->type) + " cannot be made a text"};
        const int l = n->line;
        const bool letter = isCharacter(n->type.base);
        return call(letter ? tChar : tNumber, cString, l, list(std::move(n)));
    }
    static const char* signOf(int op) {
        static const char* const k[] = {"+", "-", "*", "/", "", "%", "", "&", "|", "^", "<<", ">>", "<", "<=", ">", ">=", "==", "!="};
        return k[op];
    }
    Ptr arith(int op, Ptr a, Ptr b, int line) {
        if (op == kAdd && b->type.whole() && a->type.dims.size() == 1 && (a->type.base <= cF64 || a->type.base == cString)) return further(std::move(a), std::move(b), line);
        if (op == kAdd && b->type.whole() && b->is == Is::Const && holds(*a) && a->type.base == cChars && a->type.dims.empty()) return further(std::move(a), std::move(b), line);
        if (op == kSub && a->type.base == cChars && b->type.base == cChars && a->type.text() && b->type.text())  // how far one text begins behind the other
            return arith(kSub, call(tLength, int_, line, list(std::move(b))), call(tLength, int_, line, list(std::move(a))), line);
        a = spelled(std::move(a)), b = spelled(std::move(b));
        if (a->type.thing() || b->type.thing()) {
            if (Ptr r = operated(std::string("operator") + signOf(op), a, &b, line)) return r;
            const Type& t = a->type.thing() ? a->type : b->type;
            throw Oops{line, t.pointer ? "one cannot reckon with pointers to objects here" : "the class '" + t.cls->name + "' does not say what '" + signOf(op) + "' means here (operator" + signOf(op) + ")"};
        }
        if (op == kAdd && (a->type.base == cString || b->type.base == cString) && !a->type.array() && !b->type.array())
            return call(tJoin, cString, line, list(textOf(std::move(a)), textOf(std::move(b))));
        if (a->type.text() || b->type.text())
            throw Oops{line, op == kAdd ? "a text in quotes cannot be added to like this: begin with String(\"...\") + ..." : std::string("a text has no '") + signOf(op) + "'"};
        if (!a->type.number() || !b->type.number()) throw Oops{line, std::string("'") + signOf(op) + "' needs two numbers, not " + nameOf(a->type.number() ? b->type : a->type)};
        const bool  shift = op == kShl || op == kShr;
        const CType t     = shift ? promoted(a->type.base) : common(a->type.base, b->type.base);
        if (t >= cF32 && (op == kMod || op == kAnd || op == kOr || op == kXor || shift)) throw Oops{line, std::string("'") + signOf(op) + "' needs whole numbers" + (op == kMod ? " (fmod(a, b) takes others)" : "")};
        Value zero;
        if ((op == kDiv || op == kMod) && t < cF32 && constant(*b, zero) && zero.real() == 0.0) throw Oops{line, "division by zero"};
        Ptr n = make(Is::Arith, line, plain(t), to(std::move(a), plain(t)), to(std::move(b), plain(shift ? promoted(cU8) : t)));
        n->a  = op;
        return fold(std::move(n));
    }
    static Ptr negated(Ptr n) {
        const int l = n->line;
        return make(Is::Not, l, plain(cBool), std::move(n));
    }
    static Ptr same(int op, Ptr a, Ptr b, int line) {
        Ptr n = make(Is::Same, line, plain(cBool), std::move(a), std::move(b));
        n->a  = op;
        return n;
    }
    Ptr order(int op, Ptr a, Ptr b, int line) {
        const bool equal = op == kEqual || op == kNotEqual;
        if (nowhere(*a)) std::swap(a, b);
        if (equal && nowhere(*b) && b->b && a->type.number()) b = number(Value::of(0), int_, line);
        if (!nowhere(*b)) a = spelled(std::move(a)), b = spelled(std::move(b));
        else if (!equal) throw Oops{line, "with nullptr there is only == and !="};
        else if (a->type.text() || (a->type.chars() && a->type.dims[0] >= 0)) {
            Ptr empty_ = call(tEmpty, cBool, line, list(spelled(std::move(a))));
            return op == kEqual ? std::move(empty_) : negated(std::move(empty_));
        }
        if (points(a->type) && (nowhere(*b) || (points(b->type) && a->type.base == b->type.base))) {
            if (!equal) throw Oops{line, "pointers can only be compared with == and != here"};
            return same(op, std::move(a), std::move(b), line);
        }
        if (nowhere(*b)) throw Oops{line, nameOf(a->type) + " is no pointer: it cannot be compared with nullptr"};
        if (a->type.thing() || b->type.thing()) {
            if (Ptr r = operated(std::string("operator") + signOf(op), a, &b, line)) return condition(std::move(r));
            if (op == kNotEqual)
                if (Ptr r = operated("operator==", a, &b, line)) return negated(condition(std::move(r)));
            throw Oops{line, nameOf(a->type) + " and " + nameOf(b->type) + " cannot be compared: no operator" + signOf(op) + " says how"};
        }
        if (a->type.text() && b->type.text()) {
            if (a->type.base == cChars && b->type.base == cChars) throw Oops{line, "char texts cannot be compared like this: strcmp(a, b) == 0 does it, or a String"};
            Ptr n = make(Is::Order, line, plain(cBool), std::move(a), std::move(b));
            n->a  = op;
            return n;
        }
        if (!a->type.number() || !b->type.number()) throw Oops{line, nameOf(a->type) + " and " + nameOf(b->type) + " cannot be compared"};
        const CType t = common(a->type.base, b->type.base);
        Ptr         n = make(Is::Order, line, plain(cBool), to(std::move(a), plain(t)), to(std::move(b), plain(t)));
        n->a = op, n->b = t;
        return n;
    }
    static bool holds(const Node& n) { return n.is == Is::Local || n.is == Is::Global || n.is == Is::Element || n.is == Is::Field; }
    void        canHold(const Node& n, int line) const {
        if (!holds(n)) throw Oops{line, n.is == Is::Const && !n.plain ? "this is a constant: it keeps its value" : "what stands before the = cannot be given a value"};
        const Node* root = &n;  // (whose name is told)
        while (!root->type.fixed && (root->is == Is::Element || root->is == Is::Field) && !(root->is == Is::Field && root->kids[0]->type.ref)) root = root->kids[0].get();
        const bool leads = root == &n && n.type.dims.size() == 1 && n.type.dims[0] < 0;  // const int* p: p itself may lead elsewhere
        const bool fixed = root->type.fixed;
        while (root->name.empty() && !root->kids.empty()) root = root->kids[0].get();
        if (fixed && !leads) throw Oops{line, "'" + root->name + "' is const: it keeps its value"};
    }
    static bool isPort(const Node& n) { return n.is == Is::Native && n.fn == arduinoFunction("PORT"); }
    Ptr assign(Ptr target, Ptr v, int line) {
        if (isPort(*target)) return call(arduinoFunction("PORT="), cU8, line, list(std::move(target->kids[0]), to(std::move(v), plain(cU8))));
        canHold(*target, line);
        if (target->type.chars() && target->type.dims[0] >= 0) throw Oops{line, "a char array is not given a text like this: strcpy(" + (target->name.empty() ? "name" : target->name) + ", \"...\") does it"};
        if (target->type.array() && target->type.dims[0] >= 0) throw Oops{line, "a whole array cannot be given new values at once: its elements can, name[0] = ..."};
        if (target->is == Is::Element && target->kids[0]->type.text()) {  // a character of a text
            std::vector<Ptr> args = list(copy(*target->kids[0]), std::move(target->kids[1]), to(std::move(v), plain(char_)));
            const Type       t    = target->kids[0]->type;
            return make(Is::Assign, line, t, std::move(target->kids[0]), call(tPut, t.base, line, std::move(args)));
        }
        const Type t = target->type;
        if (t.thing() && !t.pointer) {
            if (Ptr r = operated("operator=", target, &v, line)) return r;
            if (!t.cls->foreign) {  // (the object stays the same one: others may point to it)
                Ptr r       = call(nInto, cThing, line, list(std::move(target), to(std::move(v), t), planned(t.cls, line)));
                r->type     = t;
                r->type.ref = true;
                return r;
            }
        }
        Ptr x = kept(std::move(v), t);
        return make(Is::Assign, line, t, std::move(target), std::move(x));
    }

    // ---- Functions, methods and objects
    const Shape* ownerOf(const Shape* c, const Shape::Field& f) const {
        while (c && std::none_of(c->fields.begin(), c->fields.end(), [&f](const Shape::Field& k) { return &k == &f; })) c = c->base;
        return c;
    }
    bool sees(const Shape* c) const { return inside_ && c && (inside_->extends(c) || c->extends(inside_)); }
    // How badly a value suits a parameter: 0 it is just that, -1 not at all.
    int suits(const Node& a, const Type& t, bool making = true) const {
        const Type& from = a.type;
        if (a.is == Is::Braced) return t.thing() && !t.pointer ? 1 : t.array() ? 2 : -1;
        if (nowhere(a)) return points(t) || t.text() ? 1 : a.b && t.number() ? 3 : -1;
        if (a.is == Is::Function || t.base == cCall || from.base == cCall) return t.base == cCall && t.dims.empty() && from.dims.empty() && (a.is == Is::Function || from.base == cCall) ? 0 : -1;
        if (t.ref && !t.held()) return holds(a) && from.base == t.base && (t.array() ? from.dims.size() == 1 && from.dims[0] < 0 : from.dims.empty()) ? 0 : -1;
        if (from.chars() && t.text()) return t.base == cChars ? 1 : 2;
        if (t.chars() && from.base == cChars && from.dims.empty()) return 2;
        if (t.thing() && t.pointer && from.base == cThing && from.dims.size() == 1 && !from.pointer && from.cls == t.cls) return 1;
        if (t.array() && t.base == cVoid && from.base != cVoid && hides(from)) return from.array() ? 1 : 2;
        if (t.array() || from.array()) return t.array() && from.array() && t.base == from.base && t.cls == from.cls && t.pointer == from.pointer && t.dims.size() == from.dims.size() ? 0 : -1;
        if (t.number() && from.number()) return t.base == from.base ? 0 : t.base == promoted(from.base) ? 1 : t.broken() != from.broken() ? 5 : 2 + (bytesOf(t.base) < bytesOf(from.base));
        if (t.text() && from.text()) return t.base == from.base ? 0 : 1;
        if (t.held() && from.held() && t.pointer == from.pointer) {
            if (from.base == cSerial && t.base == cThing && stream(t.cls)) return 1;
            int d = 0;
            if (from.base == t.base && t.base != cThing) return 0;
            for (const Shape* c = from.cls; c; c = c->base, ++d)
                if (c == t.cls) return d;
        }
        if (making && t.base == cThing && !t.pointer && t.dims.empty())  // f(5), and f takes a class that is made of a number
            for (const Function& f : functions_)
                if (f.makes && f.cls == t.cls && !f.takes.empty() && (f.takes.size() == 1 || f.otherwise[1]) && suits(a, f.takes[0], false) >= 0) return 8;
        return -1;
    }
    // Which function with this name (none: which constructor) suits the arguments best; null: none does (any: but there is this one). cls: whose
    // methods are meant.
    const Function* choose(const std::string& n, const Shape* cls, const std::vector<const Node*>& args, const Function** any = nullptr) const {
        for (const Shape* c = cls;; c = c->base) {
            const Function *best = nullptr, *some = nullptr;
            int             least = 1 << 20;
            for (const Function& f : functions_) {
                if (f.cls != c || (n.empty() ? !f.makes : f.makes || f.name != n)) continue;
                if (!some || f.takes.size() == args.size()) some = &f;
                int all = f.shows && args.size() >= f.takes.size() ? 1 : f.raw ? (args.size() == f.takes.size() + 1 ? 0 : -1) : args.size() > f.takes.size() ? -1 : 0;
                for (size_t i = 0; i < f.takes.size() && all >= 0; ++i) {
                    const int k = i < args.size() ? suits(*args[i], f.takes[i]) : f.otherwise[i] ? 0 : -1;
                    all         = k < 0 ? -1 : all + k;
                }
                if (all >= 0 && all < least) best = &f, least = all;
            }
            if (any && some) *any = some;
            if (some || n.empty() || !c || !c->base) return best;
        }
    }
    [[noreturn]] void unsuited(const Function& f, std::vector<Ptr> args, int l) {
        size_t least = 0, versions = 0;
        while (least < f.takes.size() && !f.otherwise[least]) ++least;
        for (const Function& g : functions_) versions += g.name == f.name && g.cls == f.cls;
        if (versions == 1) {
            const size_t most = f.takes.size() + (f.raw ? 1 : 0);
            least += f.raw ? 1 : 0;
            if (args.size() > most) throw Oops{l, f.name + "() takes " + (most == 0 ? "nothing" : std::to_string(most) + " argument" + (most == 1 ? "" : "s")) + ", not " + std::to_string(args.size())};
            if (args.size() < least) throw Oops{l, f.name + "() needs " + std::to_string(least) + " argument" + (least == 1 ? "" : "s") + ", not " + std::to_string(args.size())};
            fit(f, args, l);  // says why
        }
        std::string all;
        for (const Ptr& a : args) all += (all.empty() ? "" : ", ") + (nowhere(*a) ? "nullptr" : a->is == Is::Function ? "a function" : nameOf(a->type));
        throw Oops{l, std::string(versions > 1 ? "no version of " : "") + f.name + "() takes " + (all.empty() ? "nothing: it needs arguments" : "(" + all + ")")};
    }
    // Brings the arguments into the form that the function wants.
    void fit(const Function& f, std::vector<Ptr>& args, int l) {
        for (size_t i = 0; i < f.takes.size(); ++i) {
            if (i < args.size()) args[i] = given(std::move(args[i]), f.takes[i]);
            else args.push_back(copy(*f.otherwise[i]));
            if (f.cls ? !f.cls->foreign : !f.book) onlyRead(*args[i], f.takes[i]);
        }
        if (!f.shows) return;
        // Whatever can be printed goes to a library as a text.
        std::vector<Ptr> rest(std::make_move_iterator(args.begin() + static_cast<std::ptrdiff_t>(f.takes.size())), std::make_move_iterator(args.end()));
        args.resize(f.takes.size());
        if (f.name == "printf" || f.name == "MicroPrintf" || f.name == "Report") {
            printable(rest, 0, f.name, l);
            args.push_back(call(tFormat, cString, l, std::move(rest)));
            return;
        }
        rest = suited(f.name, std::move(rest), "|*i", l);
        args.push_back(rest.empty() ? literal("", l) : rest.size() == 1 && rest[0]->type.text() ? std::move(rest[0]) : call(arduinoText, cString, l, std::move(rest)));
    }
    static std::vector<const Node*> seen(const std::vector<Ptr>& args) {
        std::vector<const Node*> v;
        for (const Ptr& a : args) v.push_back(a.get());
        return v;
    }
    // The call of a function that has been chosen. of: the object whose method it is; direct: this one, whatever a class may have made of it that extends its own.
    Ptr callOf(const Function& f, Ptr of, std::vector<Ptr> args, int l, bool direct = false) {
        const bool foreign = f.cls ? f.cls->foreign : f.book != nullptr;
        if (f.hidden && !sees(f.cls)) throw Oops{l, "'" + f.name + "()' is private: only the class '" + f.cls->name + "' itself may use it"};
        if (!foreign && !f.from && !f.itself && !f.pure) throw Oops{l, unwritten(f)};
        Ptr x, how;
        if (f.raw) {
            x = std::move(args.back()), args.pop_back();
            how        = make(Is::Const, l, plain(cVoid));
            how->value = layout(x->type, l);
        }
        fit(f, args, l);
        if (f.raw == 1) args.push_back(call(nLaid, cVoid, l, list(std::move(x), std::move(how))));
        if (f.raw == 2) args.push_back(number(Value::of(roomOf(x->type)), int_, l));
        Ptr c;
        if (foreign && !f.cls) {  // a function of a library
            Ptr g = make(Is::Global, l, plain(cVoid));
            g->a  = m_.name(std::string(f.book->name) + ":" + f.name);
            c     = make(Is::Invoke, l, f.gives, std::move(g));
        } else if (foreign && f.still) {
            Ptr g = make(Is::Global, l, plain(cVoid));
            g->a  = classId(f.cls);
            c     = make(Is::Method, l, f.gives, std::move(g));
        } else {
            c = make(foreign || (f.dynamic && !direct) ? Is::Method : Is::Call, l, f.gives, std::move(of));
        }
        c->a    = c->is == Is::Call ? f.code : f.as;
        c->b    = foreign;
        c->name = f.name;
        for (Ptr& k : args) c->kids.push_back(std::move(k));
        if (f.raw != 2) return measured(std::move(c));
        const Type t = x->type;
        if (t.number()) return assign(std::move(x), call(nMeans, t.base, l, list(std::move(c), std::move(how))), l);
        canHold(*x, l);
        return call(nMeans, cVoid, l, list(std::move(c), std::move(how), std::move(x)), t);
    }
    // How a value lies in the memory: the type of a number; [how many, of what, how far apart]; of an object (member, of what, where) for each.
    Value layout(const Type& t, int l) {
        if (t.array()) {
            Type inner = t;
            inner.dims.erase(inner.dims.begin());
            if (t.dims[0] < 0) throw Oops{l, "how long this array is, is not known here: a function sees only where it begins"};
            return m_.list({Value::of(t.dims[0]), layout(inner, l), Value::of(roomOf(inner))});
        }
        if (t.thing() && !t.pointer && !t.cls->foreign) {
            std::vector<Value> all;
            sizeOf(t, [&](const Shape::Field& f, long long at) { all.push_back(m_.list({Value::of(static_cast<long long>(f.id)), layout(f.type, l), Value::of(at)}, Sort::Tuple)); });
            return m_.list(std::move(all), Sort::Tuple);
        }
        if (!t.number()) throw Oops{l, "the bytes of " + nameOf(t) + " are only a place in the memory, which means nothing later" + (t.text() ? ": a char array has its letters in it, char name[20]" : "")};
        return Value::of(static_cast<int>(t.base));
    }
    long long roomOf(Type t) const {
        long long n = 1;
        for (int d : t.dims) n *= std::max(0, d);
        t.dims.clear();
        return n * sizeOf(t);
    }
    int classId(const Shape* c) { return m_.name(std::string(c->book->name) + ":" + c->name); }
    // a op b, where a class says what that means; null: none does.
    Ptr operated(const std::string& op, Ptr& a, Ptr* b, int l) {
        std::vector<const Node*> with;
        if (b) with.push_back(b->get());
        if (a->type.thing() && !a->type.pointer)
            if (const Function* f = choose(op, a->type.cls, with)) return callOf(*f, std::move(a), b ? list(std::move(*b)) : std::vector<Ptr>(), l);
        with.insert(with.begin(), a.get());
        const Function* f = choose(op, nullptr, with);
        return f ? callOf(*f, nullptr, b ? list(std::move(a), std::move(*b)) : list(std::move(a)), l) : nullptr;
    }
    // What belongs to an object of this class, and is copied with it (see twin()).
    Value plan(const Shape* c) {
        if (const auto it = plans_.find(c); it != plans_.end()) return it->second;
        std::vector<Value> all;
        for (const Shape* k = c; k; k = k->base)
            for (const Shape::Field& f : k->fields) {
                const bool own = f.type.base == cThing && !f.type.cls->foreign && !f.type.pointer && !f.type.ref;
                if (f.type.array() ? f.type.dims[0] < 0 : !own) continue;
                all.push_back(m_.list({Value::of(static_cast<long long>(f.id)), own ? plan(f.type.cls) : Value::of(0)}, Sort::Tuple));
            }
        return plans_[c] = m_.list(std::move(all), Sort::Tuple);
    }
    Ptr planned(const Shape* c, int l) {
        Ptr p    = make(Is::Const, l, plain(cVoid));
        p->value = c && !c->foreign ? plan(c) : Value::of(0);
        return p;
    }
    // An object of its own: a copy, if it is that of a variable.
    Ptr own(Ptr v) {
        if (!v->type.thing() || v->type.pointer || v->type.cls->foreign || !(holds(*v) || v->type.ref)) return v;
        Type      t = v->type;
        const int l = v->line;
        for (const Function& f : functions_)  // Point(const Point& other) says itself how it is copied
            if (f.makes && f.cls == t.cls && f.takes.size() == 1 && alike(f.takes[0], t)) return construct(t.cls, list(std::move(v)), l);
        Ptr p = planned(t.cls, l);
        t.ref = t.fixed = false;
        Ptr cls = make(Is::Const, l, plain(cVoid));
        cls->value = t.cls->made;
        return call(nCopy, cThing, l, list(std::move(v), std::move(p), std::move(cls)), t);
    }
    // A value that is going to stay in a variable.
    static void onlyRead(const Node& n, const Type& t) {
        if (n.is == Is::Native && n.fn == nOther && !t.fixed) throw Oops{n.line, "what this leads to is a copy here, which can be read and not changed: write const " + std::string(nameOf(t.base)) + "*"};
    }
    Ptr kept(Ptr v, const Type& t) {
        Ptr x = to(std::move(v), t);
        onlyRead(*x, t);
        if (x->is == Is::Refer) throw Oops{x->line, "a pointer to a single number can only be given to a function here; an array of one element can be kept: int name[1]"};
        return t.ref ? std::move(x) : own(std::move(x));
    }
    Ptr given(Ptr a, const Type& t) {  // to a function
        if (t.ref && !t.held()) {      // which may change it
            if (inBox(*a)) return std::move(a->kids[0]);
            if (!holds(*a) || a->type.base != t.base || (t.array() ? a->type.dims.size() != 1 || a->type.dims[0] >= 0 : a->type.array())) throw Oops{a->line, "this function changes what it is given: here it needs a variable of the type " + nameOf(t)};
            return lent(std::move(a));
        }
        Ptr v = to(std::move(a), t);
        return t.ref || t.fixed ? std::move(v) : own(std::move(v));
    }
    static bool inBox(const Node& n) { return n.is == Is::Element && n.b == 1; }
    // The variable goes into a box, and comes out of it when the function has returned.
    Ptr lent(Ptr a) {
        const int l = a->line;
        canHold(*a, l);
        if (a->is == Is::Element && a->kids[0]->type.text()) throw Oops{l, "a single character of a text cannot be given to a function that changes it here"};
        Type t = plain(a->type.base);
        t.dims = {-1};
        Ptr r  = make(Is::Refer, l, t, std::move(a));
        r->a   = locals_;
        locals_ += 4;
        return r;
    }
    // A new object of this class.
    Ptr construct(const Shape* c, std::vector<Ptr> args, int l) {
        if (!c->whole) throw Oops{l, "the class '" + c->name + "' is only announced: what it contains is not known"};
        Type t;
        t.base = cThing, t.cls = c;
        const Function* any = nullptr;
        const Function* f   = choose("", c, seen(args), &any);
        if (args.size() == 1 && args[0]->type.thing() && !args[0]->type.pointer && args[0]->type.cls->extends(c) && (!f || !alike(f->takes[0], t))) return own(to(std::move(args[0]), t));  // Point b(a)
        if (!f && any) unsuited(*any, std::move(args), l);
        if (!f && !args.empty()) throw Oops{l, "an object of the class '" + c->name + "' is made without anything in the brackets"};
        for (const Function& g : functions_) {
            if (!g.pure || c->foreign || !c->extends(g.cls)) continue;
            const bool written = std::any_of(functions_.begin(), functions_.end(), [&](const Function& h) { return h.as == g.as && !h.pure && c->extends(h.cls); });
            if (!written) throw Oops{l, "there can be no object of the class '" + c->name + "' itself: what " + g.name + "() does, only a class that extends it says"};
        }
        if (f && f->hidden && !sees(c)) throw Oops{l, "the constructor of '" + c->name + "' is private"};
        if (f && !c->foreign && !f->from && !f->itself) throw Oops{l, unwritten(*f)};
        if (f) fit(*f, args, l);
        Ptr n = make(Is::Make, l, t);
        n->a  = c->foreign ? classId(c) : 0;
        n->b  = f && !c->foreign ? f->code : 0;
        for (Ptr& k : args) n->kids.push_back(std::move(k));
        return measured(std::move(n));
    }
    // What is in something that has been given nothing.
    Ptr empty(const Type& t, int l) {
        if (t.array() && t.dims[0] >= 0) {
            Type inner = t;
            inner.dims.erase(inner.dims.begin());
            const int  n    = t.dims[0];
            const bool made = !inner.array() && !inner.pointer && (t.base == cThing || t.base == cServo);
            Ptr        r    = make(Is::Row, l, t);
            r->a            = n;
            if (!made && !(inner.array() && inner.dims[0] >= 0)) return r;
            if (made && n > 64 && t.cls && !t.cls->foreign) {
                Ptr all   = call(nRepeat, cVoid, l, list(empty(inner, l), number(Value::of(n), int_, l), planned(t.cls, l)));
                all->type = t;
                return all;
            }
            if (made && n > 1000) throw Oops{l, "so many objects are too many here"};
            if (inner.array() && n > 64 && (t.base != cThing || t.pointer) && t.base != cServo) {
                Ptr all   = call(nRepeat, cVoid, l, list(empty(inner, l), number(Value::of(n), int_, l), planned(nullptr, l)));
                all->type = t;
                return all;
            }
            for (int i = 0; i < n; ++i) r->kids.push_back(empty(inner, l));
            return measured(std::move(r));
        }
        if (points(t)) return to(none(l), t);
        if (t.base == cThing) return construct(t.cls, {}, l);
        if (t.base == cServo) return call(nServo, cServo, l, {});
        if (t.text()) {
            Ptr v        = literal("", l);
            v->type.base = t.base;
            return v;
        }
        return number(t.broken() ? Value::of(0.0) : Value::of(0), t.base, l);
    }
    // { ... }: what it means depends on what is wanted.
    Ptr braces(Type& t) {
        const int l = now().line;
        if (t.array() && !(t.pointer && t.dims.empty())) return row(t, 0);
        need("{", "before the values");
        if (t.thing() && !t.pointer) {
            const Shape* c    = t.cls;
            const bool   made = c->foreign || std::none_of(functions_.begin(), functions_.end(), [&](const Function& f) { return f.itself && f.cls == c; });
            if (made || at("}")) return construct(c, arguments("}"), l);
            Ptr    n  = construct(c, {}, l);
            size_t i  = 0;
            n->before = true;
            for (; !at("}"); ++i) {
                if (at(".") && ahead().kind == Tok::Name && sign(ahead(2), "=")) {  // .x = 5
                    while (i < c->fields.size() && c->fields[i].name != ahead().text) {
                        Ptr skipped = empty(c->fields[i].type, l);
                        n->kids.push_back(std::move(skipped)), ++i;
                    }
                    if (i == c->fields.size()) wrong("'" + c->name + "' has no member '" + ahead().text + "' (after those that have been given)");
                    i_ += 3;
                }
                if (i >= c->fields.size()) throw Oops{l, "'" + c->name + "' has only " + std::to_string(c->fields.size()) + " members"};
                Type f = c->fields[i].type;
                n->kids.push_back(initial(f));
                if (!take(",")) break;
            }
            need("}", "after the values, or a ',' between them");
            return measured(std::move(n));
        }
        Ptr e = at("}") ? empty(t, l) : kept(assignment(), t);
        need("}", "after the value");
        return e;
    }
    Ptr initial(Type& t) {  // what stands behind a =
        if (at("{") || (t.array() && t.dims.back() != -1 && isCharacter(t.base) && now().kind == Tok::Text) || (t.chars() && now().kind == Tok::Text)) return braces(t);
        if (t.array() && t.dims[0] >= 0) wrong("the values of an array stand in { }: { 1, 2, 3 }");
        return kept(assignment(), t);
    }
    // name(values) or name{values}: the beginning of something new.
    Ptr beginning(Type& t) {
        const int l = now().line;
        if (at("{")) return braces(t);
        need("(", "before the values");
        if (t.thing() && !t.pointer && !t.ref) return construct(t.cls, arguments(), l);
        if (take(")")) return empty(t, l);
        Ptr e = kept(assignment(), t);
        need(")", "after the value");
        return e;
    }
    Ptr row(Type& t, size_t d) {  // { 1, 2, 3 }
        const int l     = now().line;
        Type      inner = t;
        inner.dims.assign(t.dims.begin() + static_cast<std::ptrdiff_t>(d) + 1, t.dims.end());
        Type own_ = inner;
        if (!inner.array() && isCharacter(t.base) && (now().kind == Tok::Text || (at("{") && ahead().kind == Tok::Text))) {  // char name[20] = "abc"
            const bool        within_ = take("{");
            const std::string s       = t_[i_++].text;
            const int         n       = static_cast<int>(std::min<size_t>(s.size(), 100000)) + 1;
            if (within_) need("}", "after the text");
            if (t.dims[d] < 0) t.dims[d] = n;
            if (n > t.dims[d]) throw Oops{l, "this text needs " + std::to_string(n) + " characters with the 0 at its end, and the char array has " + std::to_string(t.dims[d])};
            Ptr r = call(tCells, cVoid, l, list(literal(s, l), number(Value::of(t.dims[d]), int_, l)));
            own_.dims.insert(own_.dims.begin(), t.dims[d]);
            r->type = own_;
            return r;
        }
        need("{", "before the elements of the array");
        std::vector<Ptr> all;
        while (!at("}")) {
            all.push_back(inner.array() && inner.dims[0] >= 0 ? row(t, d + 1) : initial(inner));
            if (!take(",")) break;
        }
        need("}", "after the elements of the array, or a ',' between them");
        const int n = static_cast<int>(all.size());
        if (t.dims[d] < 0) t.dims[d] = std::max(1, n);
        if (n > t.dims[d]) throw Oops{l, "there are " + std::to_string(n) + " elements for an array of " + std::to_string(t.dims[d])};
        if ((inner.array() && inner.dims[0] >= 0) || (inner.held() && !inner.pointer))
            while (static_cast<int>(all.size()) < t.dims[d]) all.push_back(empty(inner, l));
        own_.dims.insert(own_.dims.begin(), t.dims[d]);
        Ptr r   = make(Is::Row, l, own_);
        r->a    = t.dims[d];
        r->kids = std::move(all);
        return measured(std::move(r));
    }
    Ptr self(int l) const {  // *this
        Type t;
        t.base = cThing, t.cls = inside_;
        Ptr v   = make(Is::Local, l, t);
        v->name = "this";
        return v;
    }
    Ptr field(Ptr of, const Shape::Field& f, int l) const {
        const Shape* c = ownerOf(of->type.cls, f);
        if (f.hidden && !sees(c)) throw Oops{l, "'" + f.name + "' is private: only the class '" + c->name + "' itself may use it"};
        Type t  = f.type;
        Ptr  n  = make(Is::Field, l, t, std::move(of));
        n->a    = f.id;
        n->b    = c->book != nullptr;
        n->name = f.name;
        return n;
    }
    Ptr variable(const Symbol& s, const std::string& n, int l) {
        if (s.where == Symbol::Constant) return number(s.value, s.type.base, l);
        if (s.where == Symbol::Alias) return copy(*s.as);
        Type       t   = s.type;
        const bool box = t.ref && !t.held();
        if (box) t.ref = false, t.dims = {-1};
        Ptr v   = make(s.where == Symbol::Local ? Is::Local : Is::Global, l, t);
        v->a    = s.at;
        v->name = n;
        if (!box) return v;
        t.dims.clear();
        Ptr e   = make(Is::Element, l, t, std::move(v), number(Value::of(0), int_, l));
        e->b    = 1;
        e->name = n;
        return e;
    }
    Ptr invoke(Ptr f, std::vector<Ptr> args, int l) {  // through a pointer to a function
        const Type t = f->type;
        if (args.size() != t.takes->size()) throw Oops{l, "this function takes " + std::to_string(t.takes->size()) + " arguments, not " + std::to_string(args.size())};
        Ptr n = make(Is::Invoke, l, *t.gives, std::move(f));
        for (size_t i = 0; i < args.size(); ++i) n->kids.push_back(given(std::move(args[i]), (*t.takes)[i]));
        return measured(std::move(n));
    }

    // ---- Expressions: reading
    Ptr expression() {  // with commas
        Ptr a = assignment();
        while (at(",")) {
            const int l = t_[i_++].line;
            Ptr       b = assignment();
            const Type t = b->type;
            a = make(Is::Comma, l, t, std::move(a), std::move(b));
        }
        return a;
    }
    Ptr assignment() {
        const Level deeper(depth_, kMostBrackets, now().line);
        Ptr         a = ternary();
        const int   l = now().line;
        static const struct {
            const char* sign;
            int         op;
        } kChanges[] = {{"+=", kAdd}, {"-=", kSub}, {"*=", kMul}, {"/=", kDiv}, {"%=", kMod}, {"&=", kAnd}, {"|=", kOr}, {"^=", kXor}, {"<<=", kShl}, {">>=", kShr}};
        if (at("=") && sign(ahead(), "{") && a->type.thing()) {  // p = {1, 2}
            ++i_;
            Type t = a->type;
            t.ref = t.fixed = false;
            Ptr v  = braces(t);
            a      = assign(std::move(a), std::move(v), l);
        } else if (take("=")) a = assign(std::move(a), assignment(), l);
        else
            for (const auto& c : kChanges)
                if (take(c.sign)) {
                    a = change(std::move(a), c.op, assignment(), l);
                    break;
                }
        return a;
    }
    Ptr change(Ptr a, int op, Ptr b, int l) {
        if (isPort(*a)) {
            Ptr all = arith(op, copy(*a), std::move(b), l);
            return assign(std::move(a), std::move(all), l);
        }
        canHold(*a, l);
        if (a->type.thing() && !a->type.pointer) {
            if (Ptr r = operated(std::string("operator") + signOf(op) + "=", a, &b, l)) return r;
            Ptr sum = arith(op, copy(*a), std::move(b), l);
            return assign(std::move(a), std::move(sum), l);
        }
        if (a->type.chars()) throw Oops{l, "a char array cannot grow: use a String, or strcat()"};
        if (a->type.text()) {
            if (op != kAdd) throw Oops{l, "of these a text only has +="};
            if (a->type.base == cChars && b->type.whole()) {
                Ptr rest = further(copy(*a), std::move(b), l);
                return assign(std::move(a), std::move(rest), l);
            }
            if (a->type.base == cChars) throw Oops{l, "a char text cannot grow: use a String, or strcat()"};
            Ptr sum = arith(kAdd, copy(*a), std::move(b), l);
            return assign(std::move(a), std::move(sum), l);
        }
        if (!a->type.number() || !b->type.number()) throw Oops{l, "numbers are needed on both sides"};
        const bool  shift = op == kShl || op == kShr;
        const CType t     = shift ? promoted(a->type.base) : common(a->type.base, b->type.base);
        if (t >= cF32 && op >= kMod && op != kPow) throw Oops{l, "this needs whole numbers"};
        const Type own = a->type;
        Ptr        n   = make(Is::Change, l, own, std::move(a), to(std::move(b), plain(shift ? promoted(cU8) : t)));
        n->a = op, n->b = t;
        n->type.fixed = false;
        return n;
    }
    Ptr ternary() {
        Ptr       c = binary(1);
        const int l = now().line;
        if (!take("?")) return c;
        Ptr a = assignment();
        need(":", "in 'condition ? a : b'");
        Ptr b = assignment();
        a = spelled(std::move(a)), b = spelled(std::move(b));
        if (nowhere(*a) || points(a->type) || a->is == Is::Function || (a->type.thing() && b->type.thing())) {
            Type t = nowhere(*a) ? b->type : a->type;
            if (t.array()) t.dims[0] = -1;
            a = to(std::move(a), t), b = to(std::move(b), t);
            return make(Is::Choose, l, t, condition(std::move(c)), std::move(a), std::move(b));
        }
        if (a->type.number() && b->type.number()) {
            const CType t = a->type.base == b->type.base ? a->type.base : common(a->type.base, b->type.base);
            return make(Is::Choose, l, plain(t), condition(std::move(c)), to(std::move(a), plain(t)), to(std::move(b), plain(t)));
        }
        if (a->type.base == cVoid && b->type.base == cVoid) return make(Is::Choose, l, plain(cVoid), condition(std::move(c)), std::move(a), std::move(b));
        if (!a->type.text() || !b->type.text()) throw Oops{l, "both values of '? :' must be of the same sort"};
        const CType t = a->type.base == b->type.base ? a->type.base : cString;
        return make(Is::Choose, l, plain(t), condition(std::move(c)), std::move(a), std::move(b));
    }
    Ptr condition(Ptr n) {
        const int l = n->line;
        if (n->type.number() || (n->type.base == cSerial && n->type.held())) return n;
        if (nowhere(*n)) return number(Value::of(0), cBool, l);
        if (points(n->type)) return same(kNotEqual, std::move(n), none(l), l);
        if (n->type.base == cChars && n->type.text()) return negated(call(tEmpty, cBool, l, list(std::move(n))));
        if (n->type.thing())
            if (Ptr r = operated("operator bool", n, nullptr, l)) return r;
        throw Oops{l, "this is neither true nor false: " + nameOf(n->type)};
    }
    Ptr binary(int least) {
        static const struct {
            const char* sign;
            int         op, level;  // op ≥ 100: && and ||
        } kOps[] = {{"||", 101, 1}, {"&&", 100, 2}, {"|", kOr, 3}, {"^", kXor, 4}, {"&", kAnd, 5}, {"==", kEqual, 6}, {"!=", kNotEqual, 6}, {"<", kLess, 7}, {"<=", kLessEqual, 7}, {">", kGreater, 7},
                    {">=", kGreaterEqual, 7}, {"<<", kShl, 8}, {">>", kShr, 8}, {"+", kAdd, 9}, {"-", kSub, 9}, {"*", kMul, 10}, {"/", kDiv, 10}, {"%", kMod, 10}};
        Ptr a = unary();
        for (;;) {
            const auto* o = std::find_if(std::begin(kOps), std::end(kOps), [this](const auto& k) { return at(k.sign); });
            if (o == std::end(kOps) || o->level < least) return a;
            const int l = t_[i_++].line;
            Ptr       b = binary(o->level + 1);
            if (o->op >= 100) a = make(o->op == 100 ? Is::And : Is::Or, l, plain(cBool), condition(std::move(a)), condition(std::move(b)));
            else if (o->op >= kLess) a = order(o->op, std::move(a), std::move(b), l);
            else a = arith(o->op, std::move(a), std::move(b), l);
        }
    }
    Ptr unary() {
        const int   l = now().line;
        const Level deeper(signs_, 4 * kMostBrackets, l);
        if (take("!")) return negated(condition(unary()));
        if (take("-")) {
            Ptr a = unary();
            if (a->type.thing())
                if (Ptr r = operated("operator-", a, nullptr, l)) return r;
            if (!a->type.number()) throw Oops{l, "'-' needs a number"};
            Ptr zero = number(a->type.broken() ? Value::of(-0.0) : Value::of(0), a->type.broken() ? a->type.base : promoted(a->type.base), l);
            Ptr r    = arith(kSub, std::move(zero), std::move(a), l);
            r->plain = true;
            return r;
        }
        if (take("+")) {  // (it makes an int of a char, so that its number is printed and not the character)
            Ptr a = unary();
            if (!a->type.number()) throw Oops{l, "'+' needs a number"};
            const CType t = a->type.whole() ? promoted(a->type.base) : a->type.base;
            return t == a->type.base ? std::move(a) : to(std::move(a), plain(t));
        }
        if (take("~")) {
            Ptr a = unary();
            if (!a->type.whole()) throw Oops{l, "'~' needs a whole number"};
            return arith(kXor, std::move(a), number(Value::of(-1), int_, l), l);
        }
        if (at("++") || at("--")) {
            const bool up = at("++");
            ++i_;
            return step(unary(), up, true, l);
        }
        if (take("&")) return place(unary(), l);
        if (take("*")) return pointed(unary(), l);
        if (at("[")) wrong("functions without a name ([]() { ... }) are not supported here: write the function above, and its name here");
        if (takeWord("new")) {
            Type t = type();
            while (take("*")) t.pointer = true;
            if (take("[")) {
                Ptr n = to(expression(), plain(cI32));
                need("]", "after the length of the array");
                Type row_ = t;
                row_.dims = {-1};
                Value known;
                if (t.held() && !t.pointer) {
                    if (!constant(*n, known) || known.i < 1 || known.i > 1000) throw Oops{l, "how many objects are made must be known beforehand here, and at most 1000"};
                    row_.dims = {static_cast<int>(known.i)};
                    Ptr all   = empty(row_, l);
                    all->type.dims = {-1};
                    return all;
                }
                if (take("(")) need(")", "after 'new ...[n]('");
                Ptr first     = empty(t, l);
                Ptr all       = call(nRow, cVoid, l, list(std::move(n), std::move(first)));
                all->type     = row_;
                return all;
            }
            if (!t.held() || t.pointer) throw Oops{l, "new makes objects and arrays: new int[10]"};
            Ptr made           = at("(") || at("{") ? beginning(t) : empty(t, l);
            made->type.pointer = true;
            return made;
        }
        if (takeWord("sizeof")) {
            const bool open = take("(");
            long long  n    = 1;
            Type       t;
            if (isType(now())) {
                t = type();
                if (take("*")) t.pointer = true;
                if (at("[")) dimensions(t);
            } else {
                const Ptr of = unary();
                t            = of->type;
                if (of->is == Is::Const && t.base == cChars) t.base = char_, t.dims = {static_cast<int>(text(of->value).size()) + 1};
            }
            const bool uno = int_ == cI16;
            for (int d : t.dims) n *= d;
            if (open) need(")", "after 'sizeof(...'");
            const bool pointer = t.dims.empty() ? t.base == cChars || t.pointer : t.dims[0] < 0;  // (of an array that a function takes only the place is known)
            return number(Value::of(pointer ? (uno ? 2 : 4) : n * sizeOf(t)), unsignedOf(int_), l);
        }
        if (at("(") && isType(ahead())) {  // (float)x
            const size_t k = pastType(i_ + 1);
            if (k > i_ + 1 && (sign(tok(k), ")") || sign(tok(k), "*") || sign(tok(k), "&"))) {
                ++i_;
                const Type t       = type();
                const bool points_ = take("*");
                take("&");
                need(")", "after the type");
                return casted(t, points_, unary(), l);
            }
        }
        return postfix();
    }
    Ptr casted(Type t, bool points_, Ptr a, int l) {  // (t)a or (t*)a
        if (t.base == cVoid && !points_) return make(Is::Comma, l, plain(cVoid), std::move(a), number(Value::of(0), int_, l));  // (void)x: it is not needed
        if (t.base == cVoid) {
            t.dims = {-1};
            Value v;
            if (!a->type.number() || nowhere(*a)) return to(std::move(a), t);
            return constant(*a, v) && v.i == 0 ? to(none(l), t) : call(nHide, cVoid, l, list(to(std::move(a), plain(cI32)), number(Value::of(0), int_, l)), t);
        }
        if (points_ && a->is == Is::Native && a->fn == nAllot) {  // (T*)malloc(...)
            if (t.number()) {
                a->kids[3]->value = Value::of(bytesOf(t.base)), a->kids[4]->value = Value::of(static_cast<int>(t.base));
                return t.dims = {-1}, a->type = t, std::move(a);
            }
            if (t.held() && t.cls) {
                Value       v;
                const auto  one = sizeOf(t);
                Ptr         n = arith(kDiv, std::move(a->kids[0]), number(Value::of(one), cU32, l), l), made = empty(t, l);
                if (constant(*n, v) && v.i == 1) return made->type.pointer = true, std::move(made);
                Ptr plan_ = planned(t.cls, l);
                return t.dims = {-1}, call(nRepeat, cVoid, l, list(std::move(made), std::move(n), std::move(plan_)), t);
            }
            throw Oops{l, "malloc() gives room for numbers and for objects of a class here: (int*)malloc(...)"};
        }
        if (a->type.array() && a->type.base == cVoid && !nowhere(*a)) {  // a void* becomes again what it was
            Ptr as = number(Value::of(static_cast<int>(isCharacter(t.base) && points_ ? cChars : t.base) + (points_ ? 0 : kItself)), int_, l);
            if (!points_ && t.number()) return to(call(nSeen, cI64, l, list(std::move(a), std::move(as))), t);
            if (!points_ && !t.pointer) throw Oops{l, "a void* is only a place: *(" + nameOf(t) + "*)p is what it leads to"};
            if (t.base == cString) throw Oops{l, "a pointer to a String is not supported here"};
            if (isCharacter(t.base)) return call(nSeen, cChars, l, list(std::move(a), std::move(as)));
            if (t.held()) {
                as->value = t.cls && !t.cls->foreign ? t.cls->made : Value::none(), as->type = plain(cVoid);
                return t.pointer = true, call(nSeen, cVoid, l, list(std::move(a), std::move(as)), t);
            }
            return t.dims = {-1}, call(nSeen, cVoid, l, list(std::move(a), std::move(as)), t);
        }
        if (!points_) return to(std::move(a), t);
        if (isCharacter(t.base) && (a->type.text() || a->type.chars())) return spelled(std::move(a));
        if (t.held()) return t.pointer = true, to(std::move(a), t);
        if (a->type.array() && a->type.base <= cF64 && t.base <= cF64 && bytesOf(a->type.base) == bytesOf(t.base)) {  // (byte*)letters: the same memory
            a->type.base = t.base;
            return a;
        }
        if (a->type.text() && bytesOf(t.base) == 1) return t.dims = {-1}, call(tCells, cVoid, l, list(std::move(a)), t);
        if (a->type.dims.size() == 1 && a->type.base <= cF64 && a->type.base != cVoid && !a->type.pointer && t.base <= cF64 && a->is != Is::Refer) {
            Ptr is = number(Value::of(static_cast<int>(a->type.base)), int_, l), as = number(Value::of(static_cast<int>(t.base)), int_, l);
            return t.dims = {-1}, call(nOther, cVoid, l, list(std::move(a), std::move(is), std::move(as)), t);
        }
        throw Oops{l, "memory of one type cannot be seen as another here (" + nameOf(a->type) + " as " + nameOf(t) + "*)"};
    }
    template <class Each>
    long long sizeOf(const Type& t, Each each) const {  // bytes of one element; of an object each(member, where it lies)
        const bool uno = int_ == cI16;
        if (t.pointer || t.base == cCall) return uno ? 2 : 4;
        if (t.base != cThing) return t.base <= cF64 ? bytesOf(t.base) : t.base == cString ? (uno ? 6 : 16) : uno ? 2 : 4;
        long long                 all = 0, most = 1;
        std::vector<const Shape*> line;
        for (const Shape* c = t.cls; c; c = c->base) line.insert(line.begin(), c);
        for (const Shape* c : line)
            for (const Shape::Field& f : c->fields) {
                Type      e = f.type;
                long long n = 1;
                for (int d : e.dims) n *= std::max(1, d);
                e.dims.clear();
                const long long one = sizeOf(e), fits = uno ? 1 : std::min(one, 8ll);  // (an Uno's processor reads any place, the others only even ones and the like)
                all = (all + fits - 1) / fits * fits;
                each(f, all);
                all += n * one, most = std::max(most, fits);
            }
        return std::max(1ll, (all + most - 1) / most * most);
    }
    long long sizeOf(const Type& t) const { return sizeOf(t, [](const Shape::Field&, long long) {}); }
    Ptr place(Ptr a, int l) {  // &a
        if (a->is == Is::Function || nowhere(*a)) return a;
        if (a->type.held()) {
            if (a->type.pointer) throw Oops{l, "pointers to pointers are not supported here"};
            a->type.pointer = true;
            return a;
        }
        if (inBox(*a)) return std::move(a->kids[0]);
        Value first;
        if (a->type.array()) return a;  // (&name is name)
        if (a->is == Is::Element && a->kids[0]->type.array() && constant(*a->kids[1], first) && first.i == 0) return std::move(a->kids[0]);  // &name[0] too
        if (a->type.text()) throw Oops{l, "a pointer to a text is not supported here; a function can take a String&, and then it changes that of its caller"};
        if (!holds(*a)) throw Oops{l, "'&' needs a variable"};
        const bool part = a->is == Is::Element;  // of an array
        Ptr        r    = lent(std::move(a));
        r->before       = part;
        return r;
    }
    // name + i of an array or a text: from there on.
    Ptr further(Ptr a, Ptr i, int l) {
        i = to(std::move(i), plain(int_));
        if (a->type.base == cChars && a->type.dims.empty()) return call(tPart, cChars, l, list(std::move(a), std::move(i)));
        Type t = a->type;
        t.dims.erase(t.dims.begin());
        return place(make(Is::Element, l, t, std::move(a), std::move(i)), l);
    }
    Ptr pointed(Ptr a, int l) {  // *a
        if (a->type.pointer && a->type.dims.empty()) {
            a->type.pointer = false, a->type.ref = true;
            return a;
        }
        if (a->type.base == cCall && a->type.dims.empty()) return a;  // (*function)()
        if (!a->type.array() && a->type.base != cChars) throw Oops{l, "'*' needs a pointer, and this is " + nameOf(a->type)};
        Type       t   = a->type.array() ? a->type : plain(char_);
        const bool box = a->type.array();
        if (box) t.dims.erase(t.dims.begin());
        return make(Is::Element, l, t, std::move(a), number(Value::of(0), int_, l));
    }
    Ptr step(Ptr a, bool up, bool before, int l) {
        if (isPort(*a)) return change(std::move(a), up ? kAdd : kSub, number(Value::of(1), int_, l), l);
        canHold(*a, l);
        if (a->type.base == cChars && a->type.dims.empty() && up) {  // *text++
            Ptr rest = further(copy(*a), number(Value::of(1), int_, l), l), was = before ? nullptr : copy(*a);
            Ptr r    = assign(std::move(a), std::move(rest), l);
            if (before) return r;
            Ptr both = make(Is::Comma, l, plain(cChars), std::move(was), std::move(r));
            both->a  = 1;  // the first one's value counts
            return both;
        }
        if (a->type.chars() || a->type.base == cChars || points(a->type)) throw Oops{l, "a pointer cannot be moved like this here: use an index, name[i]"};
        if (!a->type.number()) throw Oops{l, "++ and -- need a number"};
        const Type own = a->type;
        Ptr        n   = make(Is::Step, l, own, std::move(a));
        n->b = up ? 1 : -1, n->before = before, n->type.fixed = false;
        return n;
    }
    Ptr postfix() {
        Ptr a = primary();
        for (;;) {
            const int l = now().line;
            if (a->type.thing() && !a->type.pointer && (at("[") || at("("))) {
                const bool       index = at("[");
                std::vector<Ptr> args;
                ++i_;
                if (index) args.push_back(expression()), need("]", "after the index");
                else args = arguments();
                const char* const op = index ? "operator[]" : "operator()";
                const Function*   any = nullptr;
                const Function*   f   = choose(op, a->type.cls, seen(args), &any);
                if (!f && any) unsuited(*any, std::move(args), l);
                if (!f) throw Oops{l, index ? "this is not an array: " + nameOf(a->type) : "this is an object, not a function: " + nameOf(a->type)};
                a = callOf(*f, std::move(a), std::move(args), l);
                continue;
            }
            if (at("(") && a->type.base == cCall && a->type.dims.empty()) {
                ++i_;
                std::vector<Ptr> args = arguments();
                a = invoke(std::move(a), std::move(args), l);
                continue;
            }
            if (take("[")) {
                Ptr i = to(expression(), plain(int_));
                need("]", "after the index");
                if (a->type.text()) a = make(Is::Element, l, plain(char_), std::move(a), std::move(i));
                else if (a->type.held() && a->type.pointer) {  // to the first of several objects
                    Type t    = a->type;
                    t.pointer = false;
                    a         = make(Is::Element, l, t, std::move(a), std::move(i));
                }
                else if (a->type.array()) {
                    Type t = a->type;
                    t.dims.erase(t.dims.begin());
                    Value v;
                    if (constant(*i, v) && a->type.dims[0] > 0 && (v.i < 0 || v.i >= a->type.dims[0]))
                        throw Oops{l, "there is no element " + std::to_string(v.i) + " in an array of " + std::to_string(a->type.dims[0]) + " (they are counted from 0)"};
                    a = make(Is::Element, l, t, std::move(a), std::move(i));
                } else {
                    throw Oops{l, "this is not an array: " + nameOf(a->type)};
                }
            } else if (at("++") || at("--")) {
                const bool up = at("++");
                ++i_;
                a = step(std::move(a), up, false, l);
            } else if (at(".") || at("->")) {
                const bool arrow = at("->");
                ++i_;
                a = member(std::move(a), arrow, l);
            } else {
                return a;
            }
        }
    }
    std::vector<Ptr> arguments(const char* end = ")") {  // after the '('
        std::vector<Ptr> args;
        while (!at(end)) {
            if (at("{")) {
                args.push_back(make(Is::Braced, now().line, plain(cVoid)));
                args.back()->a = static_cast<int>(i_);
                i_             = closing(i_) + 1;
            } else {
                args.push_back(assignment());
            }
            if (!take(",")) break;
        }
        need(end, "after the arguments, or a ',' between them");
        return args;
    }
    // of.name, of->name
    Ptr member(Ptr of, bool arrow, int l) {
        if (!of->type.held()) {
            if (arrow) throw Oops{l, "'->' needs a pointer to an object, and this is " + nameOf(of->type)};
            return method(std::move(of), l);
        }
        const std::string what = of->name.empty() ? "this" : "'" + of->name + "'";
        if (of->type.pointer != arrow) throw Oops{l, what + (arrow ? " is an object, not a pointer: write . instead of ->" : " is a pointer to an object: write -> instead of .")};
        of->type.pointer = false;
        if (of->type.base != cThing) return method(std::move(of), l);
        const Shape* c      = of->type.cls;
        bool         direct = false;
        if (now().kind == Tok::Name && sign(ahead(), "::")) {  // d->Device::go(): that of this class
            const Shape* k = shapeNamed(now().text);
            if (!k || !c->extends(k)) wrong("the class '" + c->name + "' does not extend '" + now().text + "'");
            c = k, direct = true;
            i_ += 2;
        }
        const std::string n = name();
        if (const Shape::Field* f = c->field(n)) return field(std::move(of), *f, l);
        if (const Symbol* s = c->named(n)) return variable(*s, n, l);
        const Function* any = nullptr;
        if (at("(")) {
            ++i_;
            std::vector<Ptr> args = arguments();
            if (const Function* f = choose(n, c, seen(args), &any)) return callOf(*f, std::move(of), std::move(args), l, direct);
            if (any) unsuited(*any, std::move(args), l);
        } else if (choose(n, c, {}, &any), any) {
            throw Oops{l, "after ." + n + " there must be brackets: ." + n + "()"};
        }
        std::string like;
        for (const Shape* k = c; k; k = k->base) {
            for (const Shape::Field& f : k->fields)
                if (lowered(f.name) == lowered(n)) like = f.name;
            for (const Function& f : functions_)
                if (f.cls == k && lowered(f.name) == lowered(n)) like = f.name;
        }
        throw Oops{l, "the class '" + c->name + "' has no '" + n + "'" + (like.empty() ? "" : ", but '" + like + "' (capital letters count)")};
    }
    // Brings the arguments into the form that a function wants.
    std::vector<Ptr> suited(const std::string& of, std::vector<Ptr> args, const char* takes, int l) {
        size_t least = 0, most = 0;
        bool   may   = false;
        for (const char* k = takes; *k; ++k) {
            if (*k == '|') may = true;
            else ++most, least += !may;
        }
        if (args.size() < least || args.size() > most)
            throw Oops{l, of + "() takes " + (least == most ? std::to_string(most) : std::to_string(least) + " to " + std::to_string(most)) + (most == 1 ? " argument" : " arguments") + ", not " + std::to_string(args.size())};
        size_t i = 0;
        for (const char* k = takes; *k && i < args.size(); ++k) {
            if (*k == '|') continue;
            Ptr&      a    = args[i++];
            const int line = a->line;
            if (*k != 'b' && *k != 'a') a = spelled(std::move(a));
            switch (*k) {
                case 'b':
                    if (!a->type.chars()) throw Oops{line, of + "() writes into a char array (char name[20];), and this is " + nameOf(a->type)};
                    if (a->is != Is::Refer) canHold(*a, line);
                    break;
                case 'a':
                    if (!a->type.chars() && !(a->type.dims.size() == 1 && a->type.base == cU8)) throw Oops{line, of + "() writes into an array of characters or bytes (byte data[20];), and this is " + nameOf(a->type)};
                    if (a->is != Is::Refer) canHold(*a, line);
                    break;
                case 'i': a = to(std::move(a), plain(int_)); break;
                case 'l': a = to(std::move(a), plain(cI32)); break;
                case 'u': a = to(std::move(a), plain(cU32)); break;
                case 'd': a = to(std::move(a), plain(double_)); break;
                case 's':
                    if (!a->type.text()) throw Oops{a->line, of + "() needs a text here"};
                    break;
                case 'c':
                    if (a->type.whole()) a = call(tChar, cString, line, list(to(std::move(a), plain(char_))));
                    else if (!a->type.text()) throw Oops{a->line, of + "() needs a character or a text here"};
                    break;
                case 'f':
                    if (a->is != Is::Function && !(a->type.base == cCall && a->type.dims.empty())) throw Oops{a->line, of + "() needs the name of a function here, without brackets"};
                    break;
                default:  // anything that can be shown
                    if (isCharacter(a->type.base) && !a->type.array()) a = call(tChar, cString, line, list(std::move(a)));
                    else if (!a->type.number() && !a->type.text()) throw Oops{a->line, nameOf(a->type) + " cannot be printed" + (a->type.array() ? " as a whole: one element after the other can" : "")};
            }
        }
        return args;
    }
    CType real(CType t) const { return t == cArray ? int_ : t == cF64 ? double_ : t == cSChar ? char_ : t; }
    Ptr   method(Ptr a, int l) {
        const std::string n = name();
        if (!at("(")) wrong("after ." + n + " there must be brackets: ." + n + "()");
        ++i_;
        std::vector<Ptr> args = arguments();
        if (a->type.text()) {
            for (const TextMethod& t : kTextMethods) {
                if (n != t.name) continue;
                if (a->type.base == cChars && n != "c_str") throw Oops{l, "a char text has no methods; a String has"};
                args = suited(n, std::move(args), t.takes, l);
                if (n == "charAt") return make(Is::Element, l, plain(char_), std::move(a), std::move(args[0]));
                if (n == "concat") args[0] = textOf(std::move(args[0]));
                if (n == "setCharAt") args[1] = to(std::move(args[1]), plain(char_));
                if (n == "getBytes" || n == "toCharArray") {
                    const bool plus = args[0]->type.base == cU8;  // its numbers have no sign
                    if (args.size() < 3) args.push_back(number(Value::of(0), cU32, l));
                    args.push_back(number(Value::of(plus ? 1 : 0), int_, l));
                }
                Ptr target = t.changes ? copy(*a) : nullptr;
                args.insert(args.begin(), std::move(a));
                Ptr r = call(t.fn, real(t.gives), l, std::move(args));
                if (!t.changes) return r;
                return assign(std::move(target), std::move(r), l);
            }
            throw Oops{l, "a String has no method '" + n + "'"};
        }
        if (a->type.chars()) throw Oops{l, "a char text has no methods; a String has"};
        for (const ThingMethod& t : kThingMethods) {
            if (a->type.array() || a->type.base != t.of || n != t.name) continue;
            if (n == "write" && args.size() == 2 && (args[0]->type.dims.size() == 1 ? bytesOf(args[0]->type.base) == 1 : args[0]->type.text() && args[0]->type.base == cChars)) {  // the first bytes of an array, or of a text
                args[1] = to(std::move(args[1]), plain(cU32));
            } else if (n == "printf") {
                if (int_ == cI16) throw Oops{l, "an Uno's Serial has no printf(): print() one value after the other"};
                printable(args, 0, n, l);
            } else {
                args = suited(n, std::move(args), t.takes, l);
                if (n == "readBytes" || n == "readBytesUntil") {
                    const bool plus = args[args.size() - 2]->type.base == cU8;
                    args.push_back(number(Value::of(plus ? 1 : 0), int_, l));
                }
            }
            Ptr r  = make(Is::Method, l, plain(real(t.gives)), std::move(a));
            r->a   = m_.name(n);
            for (Ptr& k : args) r->kids.push_back(std::move(k));
            return r;
        }
        throw Oops{l, nameOf(a->type) + " has no method '" + n + "'"};
    }
    // What printf() and sprintf() are given. The real ones believe every % and write whatever stands in the memory if it is wrong: here it is said.
    void printable(std::vector<Ptr>& args, size_t how, const std::string& n, int l) {
        for (size_t i = how; i < args.size(); ++i) {
            if (args[i]->type.dims.empty() && args[i]->type.base == cString) throw Oops{args[i]->line, n + "() cannot take a String itself, but its characters: name.c_str()"};
            args[i] = spelled(std::move(args[i]));
            if (!args[i]->type.number() && !args[i]->type.text()) throw Oops{args[i]->line, nameOf(args[i]->type) + " cannot be printed"};
        }
        if (args.size() <= how || !args[how]->type.text()) throw Oops{l, n + "() needs a text that says how"};
        if (args[how]->is != Is::Const) return;  // (it is looked at when it is used)
        const std::string all = text(args[how]->value);
        std::string       plain;
        size_t            used = how + 1, i = 0;
        for (Slot s; s.next(all, i, plain) && s.type;) {
            if (s.type == '%') continue;
            if (int_ != cI16) used += static_cast<size_t>((s.width == -2) + (s.precision == -2));
            if (used >= args.size()) throw Oops{l, n + "(): there is no value for " + s.written + " (a real one writes whatever stands in the memory)"};
            const Type&       t  = args[used]->type;
            const std::string no = s.against(t.text() ? 's' : t.broken() ? 'f' : 'i', t.whole() ? 8 * bytesOf(t.base) : 0, 8 * bytesOf(int_));
            if (!no.empty()) throw Oops{args[used]->line, no};
            ++used;
        }
    }
    // pgm_read_byte(&table[i]), pgm_read_word(table + i): out of the program memory, which is a memory like the other here.
    Ptr stored(const std::string& n, int l) {
        const bool at = take("&");
        Ptr        e  = at ? postfix() : primary();
        if (!at) {
            if (!e->type.array() && !e->type.text()) throw Oops{l, n + "() needs a place: " + n + "(&table[i])"};
            Ptr i = take("+") ? to(expression(), plain(int_)) : number(Value::of(0), int_, l);
            Type t = e->type.array() ? e->type : plain(char_);
            if (e->type.array()) t.dims.erase(t.dims.begin());
            e = make(Is::Element, l, t, std::move(e), std::move(i));
        }
        need(")", "after the place");
        const std::string of = n.substr(9, n.find('_', 9) - 9);  // (behind pgm_read_; there is pgm_read_byte_near too)
        if (e->type.text()) return e;
        if (!e->type.number()) throw Oops{l, n + "() reads one number"};
        if (of == "float") return to(std::move(e), plain(cF32));
        if (e->type.broken()) throw Oops{l, "this number has decimals: pgm_read_float()"};
        return to(std::move(e), plain(of == "byte" ? cU8 : of == "word" ? cU16 : cU32));
    }
    static std::string lowercase(const std::string& s) { return lowered(s); }
    static std::string boardsOf(int where) { return where == OnEsp ? "the ESP32" : where == OnPico ? "the Raspberry Pi Pico" : where == OnAvr ? "the Arduino Uno and Nano" : "the ESP32 and the Pico"; }
    std::string boardName() const { return where_ == OnEsp ? "an ESP32" : where_ == OnPico ? "a Raspberry Pi Pico" : m_.pace.board == std::string("NANO") ? "an Arduino Nano" : "an Arduino Uno"; }
    [[noreturn]] void unknown(const std::string& n, int l, bool called) {
        std::vector<std::string> all;
        for (const auto& s : scopes_)
            for (const auto& [k, v] : s) all.push_back(k);
        for (const Function& f : functions_)
            if (!f.cls || sees(f.cls)) all.push_back(f.name);
        for (const auto& [k, v] : shapes_) all.push_back(k);
        for (const Shape* c = inside_; c; c = c->base)
            for (const Shape::Field& f : c->fields) all.push_back(f.name);
        for (const Known& k : kFunctions) all.push_back(k.name);
        for (const auto& k : kConstants) all.push_back(k.name);
        for (const Named& k : kMathOne) all.push_back(k.name);
        for (const char* k : {"Serial", "LED_BUILTIN", "String", "Servo", "min", "max", "abs", "constrain"}) all.push_back(k);
        for (const std::string& k : all)
            if (k != n && lowercase(k) == lowercase(n)) throw Oops{l, "'" + n + "' is not known; '" + k + "' is (capital letters count)"};
        if (n == "Serial1" || n == "Serial2") throw Oops{l, boardName() + " has only one serial port, Serial (D0 and D1); SoftwareSerial makes another one of any two pins"};
        for (const Book* b : sketchBooks())  // is it what a library brings?
            for (const char* k : {"class ", "struct ", "extern TwoWire ", "extern SPIClass "}) {
                const std::string header = b->header;
                const size_t      at_    = header.find(k + n);
                if (at_ == std::string::npos || isLetter(header[at_ + std::strlen(k) + n.size()]) || isDigit(header[at_ + std::strlen(k) + n.size()])) continue;
                throw Oops{l, "'" + n + "' belongs to a library: #include <" + b->name + "> is missing at the beginning"};
            }
        for (const auto& [k, v] : shapes_)
            if (v->names.count(n)) throw Oops{l, "'" + n + "' belongs to a class: " + k + "::" + n};
        if (where_ == OnAvr) {
            static const char* const kTimers[] = {"TCCR", "TCNT", "OCR", "ICR1", "TIMSK", "TIFR", "WGM", "COM0", "COM1", "COM2", "OCIE", "TOIE"};
            static const char* const kOthers[] = {"ADMUX", "ADCS", "ADCL", "ADCH", "ADCW", "SPCR", "SPDR", "SPSR", "TWBR", "TWCR", "TWDR", "UBRR", "UCSR", "UDR0", "EICRA", "EIMSK", "PCICR", "PCMSK", "SMCR", "MCUCR", "SREG", "EECR"};
            for (const char* k : kTimers)
                if (n.compare(0, std::strlen(k), k) == 0) throw Oops{l, "'" + n + "' is a register of the timers: they are not simulated in detail. analogWrite(), tone(), millis(), Servo.h and TimerOne.h use them for you"};
            for (const char* k : kOthers)
                if (n.compare(0, std::strlen(k), k) == 0) throw Oops{l, "'" + n + "' is a register that is not simulated: of them only those of the pins are (PORTB, DDRB, PINB ...)"};
        }
        if (now().kind == Tok::Name) throw Oops{l, "'" + n + "' is not known here: there is no such type"};
        throw Oops{l, "'" + n + "' is not known here: " + (called ? "there is no such function" : "it has not been declared (int " + n + " = ...;)")};
    }
    Ptr primary() {
        const Token t = now();
        const int   l = t.line;
        ++i_;
        if (t.kind == Tok::Whole) {
            CType type = t.isLongLong ? cI64 : t.isLong ? cI32 : int_;
            const auto v = static_cast<unsigned long long>(t.whole);
            auto       fits = [v](CType k) { return isUnsigned(k) ? bytesOf(k) == 8 || v < 1ull << (8 * bytesOf(k)) : v < 1ull << (8 * bytesOf(k) - 1); };
            // The first of int, long, long long that holds it, or of their unsigned ones after a U; one written as 0x... may be both.
            for (CType k : {type, unsignedOf(type), type == cI16 ? cI32 : cI64, type == cI16 ? cU32 : cU64, cI64, cU64}) {
                if (isUnsigned(k) && !t.based && !t.isUnsigned) continue;
                if (!isUnsigned(k) && t.isUnsigned) continue;
                if (!fits(k)) continue;
                type = k;
                break;
            }
            Ptr n    = number(Value::of(t.whole), type, l);
            n->plain = true;
            return n;
        }
        if (t.kind == Tok::Broken) {
            Ptr n    = number(castTo(Value::of(t.broken), t.isLong ? cF32 : double_), t.isLong ? cF32 : double_, l);
            n->plain = true;
            return n;
        }
        if (t.kind == Tok::Char) return number(castTo(Value::of(t.whole), char_), char_, l);
        if (t.kind == Tok::Text) {
            Ptr n    = make(Is::Const, l, plain(cChars));
            n->value = m_.str(t.text);
            return n;
        }
        if (t.kind == Tok::Sign && t.text == "(") {
            Ptr e = expression();
            need(")", "after what stands in the brackets");
            return e;
        }
        if (t.kind == Tok::Sign && t.text == "::" && now().kind == Tok::Name) {  // the global one
            const std::string n = name();
            if (const auto it = scopes_[0].find(n); it != scopes_[0].end()) return variable(it->second, n, l);
            if (take("(")) {
                std::vector<Ptr> args = arguments();
                const Function*  any  = nullptr;
                if (const Function* f = choose(n, nullptr, seen(args), &any)) return callOf(*f, nullptr, std::move(args), l);
                if (any) unsuited(*any, std::move(args), l);
            }
            unknown(n, l, false);
        }
        if (t.kind != Tok::Name) {
            --i_;
            wrong("something is missing here; there is " + here());
        }
        const std::string& n = t.text;
        if (n == "static_cast" || n == "reinterpret_cast" || n == "const_cast") {
            need("<", "after '" + n + "'");
            const Type to_     = type();
            const bool points_ = take("*");
            take("&");
            need(">", "after the type");
            need("(", "after '" + n + "<...>'");
            Ptr e = expression();
            need(")", "after what stands in the brackets");
            return casted(to_, points_, std::move(e), l);
        }
        if (n == "String" && take("(")) {
            std::vector<Ptr> args = arguments();
            if (args.empty()) return textOf(literal("", l));
            if (args.size() > 2) throw Oops{l, "String() takes a value, and how many decimals or in which base"};
            if (args.size() == 1) return textOf(std::move(args[0]));
            if (!args[0]->type.number()) throw Oops{l, "with two arguments String() needs a number first"};
            args[1] = to(std::move(args[1]), plain(int_));
            args.push_back(number(Value::of(8 * bytesOf(promoted(args[0]->type.base))), int_, l));
            return call(tNumber, cString, l, std::move(args));
        }
        if ((n == "F" || n == "PSTR" || n == "FPSTR") && take("(")) {
            Ptr e = expression();
            need(")", "after the text in " + n + "(\"...\")");
            return e;
        }
        if (n.compare(0, 9, "pgm_read_") == 0 && take("(")) return stored(n, l);
        if (n == "nullptr" || n == "NULL") {
            Ptr r = none(l);
            r->b  = n == "NULL";  // (this one can also be the number 0)
            return r;
        }
        if (n == "this") {
            if (!inside_ || !function_ || function_->still) throw Oops{l, "'this' is the object whose function runs: here there is none"};
            Ptr v           = self(l);
            v->type.pointer = true;
            return v;
        }
        if (at("::") && (shapes_.count(n) || enumNamed(n)) && !symbol(n)) return scoped(n, l);
        if (isType(t)) {  // int(x), Button(3)
            --i_;
            Type to_ = type();
            if (to_.thing() || at("{")) {
                if (!at("(") && !at("{")) throw Oops{l, "this is the name of a class, and here an object of it is needed"};
                return beginning(to_);
            }
            need("(", "after the type");
            Ptr e = expression();
            need(")", "after what stands in the brackets");
            return to(std::move(e), to_);
        }
        if (at("(")) {
            ++i_;
            return called(n, l);
        }
        if (Ptr v = known(n, l)) return v;
        if (const Function* f = find(n)) {
            Ptr v  = make(Is::Function, l, plain(cVoid));
            v->a   = f->code;
            v->name = n;
            if (f->book) throw Oops{l, "a function of a library cannot be given away here"};
            return v;
        }
        for (const auto& k : kConstants)
            if (n == k.name) return number(k.type == cF64 ? castTo(Value::of(k.number), double_) : Value::of(static_cast<long long>(k.number)), real(k.type), l);
        if (n == "Serial") {
            Ptr v = make(Is::Global, l, plain(cSerial));
            v->a  = m_.name(n);
            return v;
        }
        for (const Limit& k : kLimits)
            if (n == k.name) return number(Value::of(where_ == OnAvr ? k.avr : k.other), real(where_ == OnAvr ? k.avrType : k.otherType), l);
        for (const auto& k : kBoardWords)
            if (n == k.name) return k.where == where_ ? number(Value::of(k.number), int_, l) : throw Oops{l, "'" + n + "' is a word of " + boardsOf(k.where) + ", and this is " + boardName()};
        if (n.compare(0, 4, "DBL_") == 0) {
            const bool narrow = double_ == cF32;
            if (n == "DBL_MAX") return number(Value::of(narrow ? 3.4028234663852886e38 : std::numeric_limits<double>::max()), double_, l);
            if (n == "DBL_MIN") return number(Value::of(narrow ? 1.1754943508222875e-38 : std::numeric_limits<double>::min()), double_, l);
            if (n == "DBL_EPSILON") return number(Value::of(narrow ? 1.1920928955078125e-7 : std::numeric_limits<double>::epsilon()), double_, l);
        }
        if (n == "__func__" || n == "__FUNCTION__" || n == "__PRETTY_FUNCTION__") return literal(function_ ? function_->name : "", l);
        if (where_ == OnAvr) {
            if (const int r = registerOf(n, false); r >= 0) return call(arduinoFunction("PORT"), cU8, l, list(number(Value::of(r), int_, l)));
            if (const int k = registerOf(n, true); k >= 0) return number(Value::of(k), int_, l);
        }
        if (n.size() > 1 && n.size() < 10 && n[0] == 'B' && n.find_first_not_of("01", 1) == std::string::npos) return number(Value::of(static_cast<long long>(std::strtol(n.c_str() + 1, nullptr, 2))), int_, l);  // B00100101
        const int pin = m_.pins.named(n == "LED_BUILTIN" ? "LED" : n);
        if (pin >= 0 && n != "LED") return number(Value::of(pin), int_, l);  // A0, D5
        unknown(n, l, false);
    }
    // A variable, a constant or a member with this name; null: there is none.
    Ptr known(const std::string& n, int l) {
        if (const Symbol* s = symbol(n, 1)) return variable(*s, n, l);
        if (inside_) {
            if (const Shape::Field* f = inside_->field(n)) {
                if (function_ && function_->still) throw Oops{l, "a static function belongs to no object: it cannot use '" + n + "'"};
                return field(self(l), *f, l);
            }
            if (const Symbol* s = inside_->named(n)) return variable(*s, n, l);
        }
        const Symbol* s = symbol(n);
        return s ? variable(*s, n, l) : nullptr;
    }
    Ptr scoped(const std::string& n, int l) {  // Class::name, State::kOpen
        need("::", "here");
        std::string k = name();
        if (const Symbol* s = symbol(n + "::" + k)) return number(s->value, s->type.base, l);
        const Shape* c = shapeNamed(n);
        if (inside_)
            if (const Symbol* s = inside_->named(n + "::" + k)) return variable(*s, k, l);  // an enum class in this class
        if (!c) throw Oops{l, "'" + n + "' has no '" + k + "'"};
        if (at("::") && enums_.count(n + "::" + k)) ++i_, k += "::" + name();
        if (const Symbol* s = c->named(k)) return variable(*s, k, l);
        const bool mine = inside_ && inside_->extends(c) && function_ && !function_->still;
        if (at("(")) {
            ++i_;
            std::vector<Ptr> args = arguments();
            const Function*  any  = nullptr;
            const Function*  f    = choose(k, c, seen(args), &any);
            if (!f && any) unsuited(*any, std::move(args), l);
            if (f && !f->still && !mine) throw Oops{l, "'" + k + "()' needs an object of the class '" + n + "': name." + k + "()"};
            if (f) return callOf(*f, f->still ? nullptr : self(l), std::move(args), l, true);
        }
        if (const Shape::Field* f = c->field(k); f && mine) return field(self(l), *f, l);
        throw Oops{l, "the class '" + n + "' has no '" + k + "'"};
    }
    Ptr literal(const std::string& s, int l) {
        Ptr n    = make(Is::Const, l, plain(cChars));
        n->value = m_.str(s);
        return n;
    }
    Ptr called(const std::string& as, int l) {
        std::vector<Ptr>  args = arguments();
        const bool        out  = as.size() > 2 && as.compare(as.size() - 2, 2, "_P") == 0 && !find(as);  // sprintf_P(): a text out of the program memory
        const std::string n    = out ? as.substr(0, as.size() - 2) : as;
        if (Ptr v = known(n, l)) {
            if (v->type.base == cCall && v->type.dims.empty()) return invoke(std::move(v), std::move(args), l);
            if (v->type.thing() && !v->type.pointer) {
                const Function* any = nullptr;
                const Function* f   = choose("operator()", v->type.cls, seen(args), &any);
                if (!f && any) unsuited(*any, std::move(args), l);
                if (f) return callOf(*f, std::move(v), std::move(args), l);
            }
            throw Oops{l, "'" + n + "' is a variable, not a function"};
        }
        const Function* any = nullptr;
        if (inside_) {
            const Function* f = choose(n, inside_, seen(args), &any);
            if (f && !f->still && function_ && function_->still) throw Oops{l, "a static function belongs to no object: it cannot call " + n + "()"};
            if (f) return callOf(*f, f->still ? nullptr : self(l), std::move(args), l);
            if (any) unsuited(*any, std::move(args), l);
        }
        if (const Function* f = choose(n, nullptr, seen(args), &any)) return callOf(*f, nullptr, std::move(args), l);
        if (any) unsuited(*any, std::move(args), l);
        auto count = [&](size_t k) {
            if (args.size() != k) throw Oops{l, n + "() takes " + std::to_string(k) + (k == 1 ? " argument" : " arguments") + ", not " + std::to_string(args.size())};
            for (const Ptr& a : args)
                if (!a->type.number()) throw Oops{l, n + "() needs numbers"};
        };
        if (n == "abs") {
            count(1);
            const CType t = promoted(args[0]->type.base);
            args[0]       = to(std::move(args[0]), plain(t));
            return call(nAbs, t, l, std::move(args));
        }
        if (n == "min" || n == "max" || n == "constrain") {
            count(n == "constrain" ? 3 : 2);
            CType t = common(args[0]->type.base, args[1]->type.base);
            if (n == "constrain") t = common(t, args[2]->type.base);
            for (Ptr& a : args) a = to(std::move(a), plain(t));
            return call(n == "min" ? nMin : n == "max" ? nMax : nConstrain, t, l, std::move(args));
        }
        if (n == "sq") {
            count(1);
            Ptr b = copy(*args[0]);
            return arith(kMul, std::move(args[0]), std::move(b), l);
        }
        if (n == "bit" || n == "_BV" || n == "lowByte" || n == "highByte") {
            count(1);
            if (n == "bit") return arith(kShl, number(Value::of(1), cU32, l), std::move(args[0]), l);
            if (n == "_BV") return arith(kShl, number(Value::of(1), int_, l), std::move(args[0]), l);
            if (n == "highByte") args[0] = arith(kShr, std::move(args[0]), number(Value::of(8), int_, l), l);
            return to(arith(kAnd, std::move(args[0]), number(Value::of(255), int_, l), l), plain(cU8));
        }
        if (n == "bitSet" || n == "bitClear" || n == "bitWrite" || n == "bitToggle") {
            count(n == "bitWrite" ? 3 : 2);
            Ptr mask = arith(kShl, number(Value::of(1), cU32, l), std::move(args[1]), l), none = arith(kXor, copy(*mask), number(Value::of(0xFFFFFFFFll), cU32, l), l);
            if (n == "bitSet") return change(std::move(args[0]), kOr, std::move(mask), l);
            if (n == "bitToggle") return change(std::move(args[0]), kXor, std::move(mask), l);
            if (n == "bitClear") return change(std::move(args[0]), kAnd, std::move(none), l);
            Ptr set = change(copy(*args[0]), kOr, std::move(mask), l), clear = change(std::move(args[0]), kAnd, std::move(none), l);
            const Type t = set->type;
            return make(Is::Choose, l, t, condition(std::move(args[2])), std::move(set), std::move(clear));
        }
        if (n == "sprintf" || n == "snprintf") {
            const size_t how = n == "sprintf" ? 1 : 2;
            if (args.size() <= how || !args[0]->type.chars()) throw Oops{l, n + "() needs a char array to write into (char name[20];), and a text that says how"};
            canHold(*args[0], l);
            printable(args, how, n, l);
            if (how == 1) args.insert(args.begin() + 1, number(Value::of(0), cU32, l));
            args[1] = to(std::move(args[1]), plain(cU32));
            return call(tPrintf, int_, l, std::move(args));
        }
        if (n == "sscanf") {
            if (args.size() < 3) throw Oops{l, "sscanf() needs a text, how it is written, and places for the values: sscanf(line, \"%d\", &x)"};
            for (size_t i = 0; i < 2; ++i) {
                args[i] = spelled(std::move(args[i]));
                if (!args[i]->type.text()) throw Oops{l, "sscanf() needs two texts first"};
            }
            for (size_t i = 2; i < args.size(); ++i)
                if (args[i]->type.dims.size() != 1 || args[i]->type.base > cF64) throw Oops{l, "sscanf() needs the place of a variable: &name"};
            return call(tScan, int_, l, std::move(args));
        }
        if (n == "strtok") {
            if (args.size() != 2) throw Oops{l, "strtok() takes a text (or NULL, to go on with the last one) and the characters that separate"};
            const bool fresh = !nowhere(*args[0]);
            args[0] = to(std::move(args[0]), plain(cChars)), args[1] = to(std::move(args[1]), plain(cChars));
            args.insert(args.begin(), number(Value::of(fresh ? 1 : 0), int_, l));
            return call(tToken, cChars, l, std::move(args));
        }
        if (n == "sei" || n == "cli") return count(0), number(Value::of(0), plain(cVoid).base, l);
        if (n == "strtod" || n == "strtof") {
            if (args.size() != 2 || !nowhere(*args[1])) throw Oops{l, n + "() takes a text and NULL here: " + n + "(text, NULL)"};
            args.pop_back();
            args[0] = to(std::move(args[0]), plain(cChars));
            return call(tToFloat, n == "strtof" ? cF32 : double_, l, std::move(args));
        }
        if (n == "memcmp") {
            if (args.size() != 3) throw Oops{l, "memcmp() needs two arrays or texts, and how many bytes"};
            for (size_t i = 0; i < 2; ++i) {
                const Type& t = args[i]->type;
                if (t.base == cString || (!t.text() && (t.dims.size() != 1 || t.base > cF64))) throw Oops{l, "memcmp() needs two arrays or texts, and how many bytes"};
                args.push_back(number(Value::of(t.text() ? 0 : t.broken() || t.base >= cF32 ? -bytesOf(t.base) : bytesOf(t.base)), int_, l));
            }
            args[2] = to(std::move(args[2]), plain(cU32));
            return call(tMemcmp, int_, l, std::move(args));
        }
        if (n == "strtol" || n == "strtoul") {
            if (args.size() != 3 || !nowhere(*args[1])) throw Oops{l, n + "() takes a text, NULL and the base here: " + n + "(text, NULL, 16)"};
            args.erase(args.begin() + 1);
            args[0] = to(std::move(args[0]), plain(cChars)), args[1] = to(std::move(args[1]), plain(int_));
            return call(tStrtol, n == "strtol" ? cI32 : cU32, l, std::move(args));
        }
        if (n == "memcpy" || n == "memmove") {
            if (args.size() != 3 || args[0]->type.dims.empty() || args[1]->type.dims.empty() || args[0]->type.base > cF64 || args[1]->type.base > cF64 || args[0]->type.base == cVoid || args[1]->type.base == cVoid)
                throw Oops{l, n + "() needs two arrays of numbers here, and how many bytes: " + n + "(to, from, sizeof(to))"};
            if (args[0]->is != Is::Refer) canHold(*args[0], l);
            const int one = bytesOf(args[0]->type.base);
            args[2]       = to(std::move(args[2]), plain(cU32));
            if (args[0]->type.base != args[1]->type.base) {
                for (int k : {0, 1}) args.push_back(number(Value::of(static_cast<int>(args[static_cast<size_t>(k)]->type.base)), int_, l));
                return call(tMemcpyOther, cVoid, l, std::move(args));
            }
            return call(one == 1 ? tMemcpy<1> : one == 2 ? tMemcpy<2> : one == 4 ? tMemcpy<4> : tMemcpy<8>, cVoid, l, std::move(args));
        }
        const bool ps = n.compare(0, 3, "ps_") == 0, caps = n.compare(0, 10, "heap_caps_") == 0;
        const std::string allot = n.substr(ps ? 3 : caps ? 10 : 0);
        if ((ps || caps) && where_ != OnEsp) throw Oops{l, n + "() is a word of the ESP32: malloc() does it here"};
        if (allot == "malloc" || allot == "calloc") {
            const size_t needs = (allot == "calloc" ? 2u : 1u) + (caps ? 1u : 0u);
            if (args.size() != needs) throw Oops{l, n + "() takes " + std::string(allot == "calloc" ? "how many, and how many bytes each of them has" : "how many bytes") + (caps ? ", and where: MALLOC_CAP_8BIT" : "")};
            for (Ptr& a : args) a = to(std::move(a), plain(cU32));
            Ptr where = caps ? std::move(args.back()) : number(Value::of(0), cU32, l), bytes = allot == "calloc" ? arith(kMul, std::move(args[0]), std::move(args[1]), l) : std::move(args[0]);
            std::vector<Ptr> all = list(to(std::move(bytes), plain(cU32)), number(Value::of(ps ? 1 : caps ? 2 : 0), int_, l), std::move(where));
            all.push_back(number(Value::of(1), int_, l)), all.push_back(number(Value::of(static_cast<int>(cU8)), int_, l));
            Type v = plain(cVoid);
            v.dims = {-1};
            return call(nAllot, cVoid, l, std::move(all), v);
        }
        if (allot == "free") {
            if (args.size() != 1 || !(args[0]->type.array() || args[0]->type.pointer || nowhere(*args[0]))) throw Oops{l, n + "() takes what malloc() has given"};
            return make(Is::Comma, l, plain(cVoid), std::move(args[0]), number(Value::of(0), int_, l));
        }
        if (allot == "realloc") throw Oops{l, n + "() is not there: malloc() a new piece, memcpy(), and free() the old one"};
        if (n == "itoa" || n == "ltoa" || n == "utoa" || n == "ultoa") {
            const CType t = n == "itoa" ? int_ : n == "utoa" ? unsignedOf(int_) : n == "ltoa" ? cI32 : cU32;
            if (args.size() == 3) args[0] = to(std::move(args[0]), plain(t));
            args = suited(n, std::move(args), "*bi", l);
            args.push_back(number(Value::of(8 * bytesOf(t)), int_, l));
            return call(tItoa, cChars, l, std::move(args));
        }
        if (n == "memset") {
            if (args.size() != 3 || args[0]->type.dims.size() != 1 || args[0]->type.base > cF64) throw Oops{l, "memset() needs an array of numbers, a byte, and how many bytes: memset(name, 0, sizeof(name))"};
            if (args[0]->is != Is::Refer) canHold(*args[0], l);
            const CType t = args[0]->type.base;
            args[1] = to(std::move(args[1]), plain(int_)), args[2] = to(std::move(args[2]), plain(cU32));
            args.push_back(number(Value::of(bytesOf(t)), int_, l)), args.push_back(number(Value::of(static_cast<int>(t)), int_, l));
            return call(tMemset, cVoid, l, std::move(args));
        }
        // The C library's functions: on an Uno all numbers with decimals are floats; elsewhere float in gives float out.
        const bool single = int_ == cI32 && n != "radians" && n != "degrees" && std::all_of(args.begin(), args.end(), [](const Ptr& a) { return a->type.dims.empty() && a->type.base == cF32; });
        // sinf(), sqrtf(): a float in, a float out
        const std::string stem = n.size() > 3 && n.back() == 'f' && n != "squaref" && n != "radiansf" && n != "degreesf" ? n.substr(0, n.size() - 1) : n;
        auto math = [&](NativeFn fn, size_t k) {
            count(k);
            for (Ptr& a : args) a = to(stem == n ? std::move(a) : to(std::move(a), plain(cF32)), plain(double_));
            Ptr r = call(fn, double_, l, std::move(args));
            return single || stem != n ? to(std::move(r), plain(cF32)) : std::move(r);
        };
        if (where_ == OnAvr && (stem == "log2" || stem == "exp2")) throw Oops{l, "the library of " + boardName() + " has no " + n + "(): " + (stem == "log2" ? "log(x) / log(2)" : "pow(2, x)") + " does it"};
        if (where_ != OnAvr && n == "square") throw Oops{l, "square() is a word of the Arduino Uno's library: sq(x) does it everywhere"};
        for (const Named& k : kMathOne)
            if (stem == k.name) return math(k.fn, 1);
        for (const Named& k : kMathTwo)
            if (stem == k.name) return math(k.fn, 2);
        if (stem == "round" && int_ == cI32) return math(nRoundOff, 1);  // (an Uno's is a macro that gives a long)
        for (const Known& k : kFunctions) {
            if (n != k.name && !(stem == "round" && stem == k.name)) continue;
            if (k.where && !(k.where & where_)) {
                throw Oops{l, n + "() is a word of " + boardsOf(k.where) + ", and this is " + boardName() + (n.compare(0, 4, "ledc") == 0 ? ": analogWrite(pin, 0 ... 255) dims here" : "")};
            }
            args = suited(n, std::move(args), k.takes, l);
            return call(k.fn ? k.fn : arduinoFunction(k.name), real(k.gives), l, std::move(args));
        }
        unknown(n, l, true);
    }

    // ---- Expressions: writing
    static bool simple(const Node& n) {  // working it out changes nothing
        return n.is != Is::Assign && n.is != Is::Change && n.is != Is::Step && n.is != Is::Call && n.is != Is::Method && n.is != Is::Make && n.is != Is::Refer && n.is != Is::Invoke &&
               std::all_of(n.kids.begin(), n.kids.end(), [](const Ptr& k) { return simple(*k); });
    }
    void load(const Node& n, bool lent_ = false) { emit(n.is == Is::Local ? oLocal : oGlobal, n.a, n.is == Is::Local && lent_); }
    void store(const Node& n) { emit(n.is == Is::Local ? oSetLocal : oSetGlobal, n.a); }
    void taken(const Type& t) {  // an element of an array
        if (mixed_ && t.number()) emit(oCast, 0, 1, t.base);
    }
    // What a library gave is of the type that its header promises.
    void sure(const Type& t) {
        if (t.number()) emit(oCast, 0, 0, t.base);
        else if (t.text()) native(nSure, 1);
    }
    // After a call: what is in the boxes goes back into the variables.
    void returned(const Node& n) {
        for (const Ptr& k : n.kids) {
            if (k->is != Is::Refer) continue;
            const Node& t = *k->kids[0];
            if (k->before) {
                emit(oLocal, k->a + 1), emit(oLocal, k->a + 2), emit(oLocal, k->a), emit(oLocal, k->a + 3), native(nBack, 4), emit(oPop);
                continue;
            }
            emit(oLocal, k->a), constant(Value::of(0)), emit(oElement);
            if (n.b && n.is != Is::Make) sure(t.type);
            if (t.is == Is::Element) emit(oLocal, k->a + 1), emit(oLocal, k->a + 2), emit(oSetElement), emit(oPop);
            else if (t.is == Is::Field) emit(oLocal, k->a + 1), emit(oSetAttr, t.a);
            else store(t);
        }
    }
    static bool known(const Node& n) {  // can it be worked out now?
        return (n.is == Is::Const && !n.value.nothing()) || (n.is == Is::Row && std::all_of(n.kids.begin(), n.kids.end(), [](const Ptr& k) { return known(*k); }));
    }
    Value table(const Node& n) {
        if (n.is == Is::Const) return n.value;
        std::vector<Value> all;
        for (const Ptr& k : n.kids) all.push_back(table(*k));
        const Type& t = n.type;
        while (static_cast<int>(all.size()) < n.a) all.push_back(points(t) || t.held() ? Value::none() : t.base == cString || t.base == cChars ? m_.str("") : t.base == cF32 || t.base == cF64 ? Value::of(0.0) : Value::of(0));
        const Value l                  = m_.list(std::move(all));
        static_cast<List*>(l.o)->fixed = true;
        return l;
    }
    // Puts the value on the stack; with keep = false only what it does counts, and nothing stays there.
    void value(const Node& n, bool keep = true) {
        const int was = line_;
        line_         = n.line;
        switch (n.is) {
            case Is::Const:
                if (keep) constant(n.value);
                break;
            case Is::Local: case Is::Global:
                if (keep) load(n);
                break;
            case Is::Function: {
                Func* f = m_.make<Func>(n.a);
                constant(Value::of(static_cast<Object*>(f)));
                break;
            }
            case Is::Cast:
                value(*n.kids[0], keep);
                if (keep && !n.type.held()) emit(oCast, n.kids[0]->type.base == cU64, 0, n.type.base);
                break;
            case Is::Arith:
                value(*n.kids[0], keep), value(*n.kids[1], keep);
                if (keep) emit(oArith, 0, 0, n.a, n.type.base);
                break;
            case Is::Order:
                value(*n.kids[0], keep), value(*n.kids[1], keep);
                if (keep) emit(oOrder, 0, 0, n.a, n.b);
                break;
            case Is::And: case Is::Or: {
                const bool both = n.is == Is::And;
                value(*n.kids[0]);
                const int j = emit(both ? oIfFalse : oIfTrue);
                value(*n.kids[1], keep);
                if (keep) {
                    emit(oTruth);
                    const int end = emit(oJump);
                    land(j);
                    constant(Value::of(both ? 0 : 1));
                    land(end);
                } else {
                    land(j);
                }
                break;
            }
            case Is::Not:
                value(*n.kids[0], keep);
                if (keep) emit(oNot), emit(oTruth);
                break;
            case Is::Choose: {
                value(*n.kids[0]);
                const int no = emit(oIfFalse);
                value(*n.kids[1], keep);
                const int end = emit(oJump);
                land(no);
                value(*n.kids[2], keep);
                land(end);
                break;
            }
            case Is::Assign: {
                const Node& t = *n.kids[0];
                value(*n.kids[1]);
                if (t.is == Is::Element) {
                    value(*t.kids[0]), value(*t.kids[1]), emit(oSetElement);
                    if (!keep) emit(oPop);
                } else if (t.is == Is::Field) {
                    if (keep) emit(oDup);
                    value(*t.kids[0]), emit(oSetAttr, t.a);
                } else {
                    if (keep) emit(oDup);
                    store(t);
                }
                break;
            }
            case Is::Change: case Is::Step: {
                const Node& t     = *n.kids[0];
                const bool  step  = n.is == Is::Step, element = t.is == Is::Element, member_ = t.is == Is::Field;
                const CType in    = step ? promoted(t.type.base) : static_cast<CType>(n.b);
                const bool  after = step && !n.before && keep;  // x++: the old value is what counts
                const bool first  = !step && !simple(*n.kids[1]);  // a += f(): f() comes first, and may change a
                if (first) value(*n.kids[1]);
                if (element) value(*t.kids[0]), value(*t.kids[1]), emit(oDup2), emit(oElement), taken(t.type);
                else if (member_) value(*t.kids[0]), emit(oDup), emit(oAttr, t.a);
                else load(t);
                if (after) {
                    emit(oDup);
                    if (element) emit(oRot4);  // the old value goes below the array and its index
                    if (member_) emit(oRot3);
                }
                if (in != t.type.base) emit(oCast, t.type.base == cU64, 0, in);
                if (step) constant(in >= cF32 ? Value::of(1.0) : Value::of(1));
                else if (first && member_) emit(oRot3), emit(oRot3);
                else if (first) emit(element ? oRoll4 : oSwap);
                else value(*n.kids[1]);
                line_ = n.line;
                emit(oArith, 0, 0, step ? (n.b > 0 ? kAdd : kSub) : n.a, in);
                if (in != t.type.base) emit(oCast, in == cU64, 0, t.type.base);
                if (element) {
                    emit(oRot3), emit(oSetElement);
                    if (after || !keep) emit(oPop);
                } else if (member_) {
                    if (keep && !after) emit(oDup), emit(oRot3);
                    emit(oSwap), emit(oSetAttr, t.a);
                } else {
                    if (keep && !after) emit(oDup);
                    store(t);
                }
                break;
            }
            case Is::Element:
                value(*n.kids[0], keep), value(*n.kids[1], keep);
                if (keep) line_ = n.line, emit(oElement), taken(n.type);
                if (keep && n.type.base == cUChar && n.kids[0]->type.text()) emit(oCast, 0, 0, cUChar);
                break;
            case Is::Native: case Is::Method:
                for (const Ptr& k : n.kids) value(*k);
                line_ = n.line;
                if (n.is == Is::Native) native(n.fn, static_cast<int>(n.kids.size()));
                else emit(oCallAttr, static_cast<int>(n.kids.size()) - 1, n.a);
                returned(n);
                if (!keep) emit(oPop);
                else if (n.b) sure(n.type);
                else if (n.type.number()) emit(oCast, 0, 0, n.type.base);
                break;
            case Is::Call:
                for (const Ptr& k : n.kids) value(*k);
                line_ = n.line;
                emit(oCallFn, n.a);
                returned(n);
                if (!keep) emit(oPop);
                break;
            case Is::Invoke:
                for (const Ptr& k : n.kids) value(*k);
                line_ = n.line;
                emit(oCall, static_cast<int>(n.kids.size()) - 1, -1);
                returned(n);
                if (!keep) emit(oPop);
                else if (n.b) sure(n.type);
                break;
            case Is::Comma: value(*n.kids[0], keep && n.a), value(*n.kids[1], keep && !n.a); break;
            case Is::Field:
                value(*n.kids[0], keep);
                if (!keep) break;
                line_ = n.line;
                emit(oAttr, n.a);
                if (n.b) sure(n.type);
                break;
            case Is::Same:
                value(*n.kids[0], keep), value(*n.kids[1], keep);
                if (keep) emit(n.a == kEqual ? oIs : oIsNot), emit(oTruth);
                break;
            case Is::Make: {
                const Shape* c = n.type.cls;
                if (c->foreign) emit(oGlobal, n.a);
                else constant(c->made), native(nObject, 1);
                if (!n.before)
                    for (const Ptr& k : n.kids) value(*k);
                line_ = n.line;
                if (c->foreign) emit(oCall, static_cast<int>(n.kids.size()), -1);
                else emit(oCallFn, n.b);
                if (n.before)
                    for (size_t i = 0; i < n.kids.size(); ++i) emit(oDup), value(*n.kids[i]), emit(oSwap), emit(oSetAttr, c->fields[i].id);
                returned(n);
                if (!keep) emit(oPop);
                break;
            }
            case Is::Refer: {
                const Node& t = *n.kids[0];
                if (t.is == Is::Element) {
                    value(*t.kids[0]), emit(oSetLocal, n.a + 1), value(*t.kids[1]), emit(oSetLocal, n.a + 2);
                    if (n.before) {
                        for (int k : {3, 0}) emit(oLocal, n.a + 1), emit(oLocal, n.a + 2), native(nTail, 2), emit(oSetLocal, n.a + k);
                        if (keep) emit(oLocal, n.a);
                        break;
                    }
                    emit(oLocal, n.a + 1), emit(oLocal, n.a + 2), emit(oElement);
                } else if (t.is == Is::Field) {
                    value(*t.kids[0]), emit(oDup), emit(oSetLocal, n.a + 1), emit(oAttr, t.a);
                } else {
                    load(t, true);
                }
                emit(oArray, 1, 1, t.type.base), emit(oDup), emit(oSetLocal, n.a);
                if (!keep) emit(oPop);
                break;
            }
            case Is::Braced: break;
            case Is::Row:
                if (n.kids.size() > 4 && known(n)) constant(table(n)), constant(Value::of(0)), native(nCopy, 2);
                else {
                    for (const Ptr& k : n.kids) value(*k);
                    emit(oArray, n.a, static_cast<int>(n.kids.size()), points(n.type) || n.type.pointer || n.type.held() || (n.type.dims.size() > 1 && n.kids.size() < static_cast<size_t>(n.a)) ? cThing : n.type.base);
                }
                if (!keep) emit(oPop);
                break;
        }
        line_ = was;
    }

    // ---- Variables
    const Symbol* symbol(const std::string& n, size_t from = 0) const {  // from 1: only those of the function
        for (size_t i = scopes_.size(); i-- > from;) {
            const auto it = scopes_[i].find(n);
            if (it != scopes_[i].end()) return &it->second;
        }
        return nullptr;
    }
    CType enumeration(Shape* in = nullptr) {  // in: the class in which it stands
        ++i_;
        const bool  own_ = takeWord("class");
        std::string n;
        if (now().kind == Tok::Name) n = name();
        const CType base = take(":") ? type().base : int_;
        const auto  add_ = [&](const std::string& k, const Symbol& s) { (in ? in->names : scopes_.back())[k] = s; };
        if (!n.empty()) enums_[in ? in->name + "::" + n : n] = base;
        need("{", "before the names of the 'enum'");
        long long v = 0;
        while (!at("}")) {
            const int         l = now().line;
            const std::string k = name();
            if (take("=")) {
                Ptr   e = ternary();
                Value x;
                if (!constant(*e, x)) throw Oops{l, "the value must be known beforehand"};
                v = x.i;
            }
            Symbol s;
            s.where = Symbol::Constant, s.type = plain(base), s.value = Value::of(v++);
            add_(n + "::" + k, s);
            if (!own_) add_(k, s);
            if (!take(",")) break;
        }
        need("}", "after the names of the 'enum'");
        return base;
    }
    // Something that a reference is going to stand for: worked out once, with its value left where it is.
    std::shared_ptr<Node> alias(Ptr of, int l) {
        const auto keep = [&](Ptr& part) {  // the array, its index or the object
            if (part->is == Is::Const) return;
            const int at_ = locals_++;
            value(*part), emit(oSetLocal, at_);
            Ptr v       = make(Is::Local, l, part->type);
            v->a        = at_;
            v->name     = part->name;
            part        = std::move(v);
        };
        if (!holds(*of)) throw Oops{l, "a reference needs a variable to refer to"};
        if (inBox(*of)) return std::shared_ptr<Node>(std::move(of));
        for (Ptr& k : of->kids) keep(k);
        return std::shared_ptr<Node>(std::move(of));
    }
    // extern int count; that is written elsewhere, perhaps further down
    void announce() {
        ++i_;
        const Type first = type();
        do {
            Type              t = first;
            const std::string n = declarator(t);
            if (at("(")) return past(";");  // (a function: they are all known)
            if (scopes_.back().count(n)) continue;
            Symbol s;
            s.where = Symbol::Global, s.at = m_.name(n), s.type = t;
            s.type.ref        = !t.fixed && inBox(n, t);
            scopes_.back()[n] = s;
            announced_.insert(n);
        } while (take(","));
        need(";", "at the end of the declaration");
    }
    void declaration(bool global) {
        const int l = now().line;
        line_       = l;
        if (!global && isShape()) wrong("a struct or a class must stand outside of the functions here");
        bool  still = false;
        Type  first;
        const auto tail = tails_.find(i_);
        if (tail != tails_.end()) first = tail->second;
        else if (isEnum()) {
            first = plain(enumeration());
            if (take(";")) return;
        } else {
            if (!isType(now())) {
                if (now().kind == Tok::Name && ahead().kind == Tok::Name) unknown(name(), l, false);
                wrong(global ? "outside of functions there can only be declarations; this belongs into setup() or loop()" : "a type is missing");
            }
            first = type(&still);
        }
        do {
            Type t = first;
            if (now().kind == Tok::Name && sign(ahead(), "::")) {  // int Button::count = 0;
                const Shape* c = shapeNamed(now().text);
                if (!c || !global) wrong("the class '" + now().text + "' is not known here");
                i_ += 2;
                const std::string k = declarator(t);
                const auto        it = c->names.find(k);
                if (it == c->names.end() || it->second.where != Symbol::Global) throw Oops{l, "the class '" + c->name + "' has no static member '" + k + "'"};
                inside_ = c;
                value(at("=") ? (++i_, *initial(t)) : at("(") || at("{") ? *beginning(t) : *empty(t, l));
                inside_ = nullptr;
                emit(oSetGlobal, it->second.at);
                continue;
            }
            const std::string n = declarator(t);
            if (t.base == cVoid && !(t.dims.size() == 1 && t.dims[0] < 0)) throw Oops{l, "a variable cannot be void"};  // (a void* can)
            const bool foreseen = global && announced_.erase(n) > 0;
            if (foreseen && (scopes_.back()[n].type.base != t.base || scopes_.back()[n].type.dims.size() != t.dims.size())) throw Oops{l, "'" + n + "' is announced as something else (extern)"};
            if (!foreseen && scopes_.back().count(n)) throw Oops{l, "'" + n + "' is declared twice"};
            const bool everywhere = global || still;
            Symbol     s;
            if (t.ref) {
                const bool round = !at("=");
                if (round ? !(at("(") || at("{")) : false) throw Oops{l, "a reference needs a variable to refer to at once: " + nameOf(t) + "& " + n + " = ...;"};
                const std::string close = at("(") ? ")" : at("{") ? "}" : "";
                ++i_;
                Ptr e = assignment();
                if (!close.empty()) need(close.c_str(), "after the variable");
                if (t.base == cArray) t = e->type, t.ref = true;
                if (!t.held() || t.pointer) {
                    if (everywhere) throw Oops{l, "a reference to a number can only stand in a function here"};
                    if (e->type.base != t.base) throw Oops{l, "a reference to " + nameOf(t) + " cannot refer to " + nameOf(e->type)};
                    s.where = Symbol::Alias, s.as = alias(std::move(e), l), s.type = s.as->type;
                    scopes_.back()[n] = s;
                    continue;
                }
                s.where = everywhere ? Symbol::Global : Symbol::Local, s.type = t;
                s.at    = everywhere ? m_.name(global ? n : "." + n + std::to_string(++hidden_)) : locals_++;
                value(*to(std::move(e), t)), emit(everywhere ? oSetGlobal : oSetLocal, s.at);
                scopes_.back()[n] = s;
                continue;
            }
            s.where = everywhere ? Symbol::Global : Symbol::Local;
            s.at    = everywhere ? m_.name(global ? n : "." + n + std::to_string(++hidden_)) : locals_++;
            // A static variable of a function gets its value only once.
            int once = -1, flag = 0;
            if (still && !global) {
                flag = m_.name("." + std::to_string(++hidden_));
                emit(oIsSet, flag);
                once = emit(oIfTrue);
            }
            Ptr  e;  // what it begins with; null: nobody knows
            if (at("=") && t.base != cArray) {
                ++i_;
                const Token& next_ = now();
                if (t.base == cChars && t.dims.empty() && (next_.kind == Tok::Name || sign(next_, "&") || sign(next_, "("))) {  // char* p = name; is that array itself
                    Ptr x = assignment();
                    if (x->type.chars()) t = x->type, t.fixed = first.fixed;
                    e = kept(std::move(x), t);
                } else {
                    e = initial(t);
                }
            } else if (take("=")) {  // auto
                e = assignment();
                t = e->type, t.fixed = first.fixed, t.ref = false;
                if (e->is == Is::Function || nowhere(*e)) throw Oops{l, "'auto' cannot tell what type this is"};
                if (t.array()) t.dims[0] = -1;
                e = kept(std::move(e), t);
            } else if (at("(") || at("{")) {
                if (t.base == cArray) throw Oops{l, "'auto' needs a value: auto " + n + " = ...;"};
                e = beginning(t);
            } else {
                if (t.base == cArray) throw Oops{l, "'auto' needs a value"};
                if (t.fixed && (t.number() || t.text())) throw Oops{l, "a const needs its value at once"};
                if (t.array() && t.dims[0] < 0 && !starred_) throw Oops{l, "the length of the array is missing: " + n + "[10]"};
                if (everywhere || t.text() || t.array() || (t.held() && !t.pointer)) e = empty(t, l);
            }
            Value      v;
            const bool boxed = !t.fixed && inBox(n, t);
            if (boxed) e = call(nBox, cVoid, l, list(e ? std::move(e) : empty(t, l)));
            if (e && t.fixed && t.number() && !foreseen && constant(*e, v)) {  // known beforehand: no variable at all is needed
                s.where = Symbol::Constant, s.value = v;
            } else if (e) {
                line_ = l;
                value(*e);
                line_ = l;
                emit(everywhere ? oSetGlobal : oSetLocal, s.at);
            } else {
                emit(oForget, s.at);  // (what is in it nobody knows: using it is an error)
            }
            if (once >= 0) {
                constant(Value::of(1)), emit(oSetGlobal, flag);
                land(once);
            }
            s.type            = t;
            s.type.ref        = boxed;
            scopes_.back()[n] = s;
        } while (take(","));
        need(";", "at the end of the declaration");
    }

    // ---- Statements
    struct Loop {
        bool             isSwitch;
        std::vector<int> ends, again;
        std::vector<std::pair<long long, int>> cases;
        int              otherwise = -1;
    };
    void block() {
        scopes_.emplace_back();
        const int from = now().line;
        need("{", "before the block");
        while (!at("}")) {
            if (now().kind == Tok::End) throw Oops{from, "this '{' is never closed"};
            statement();
        }
        ++i_;
        scopes_.pop_back();
    }
    int jumpUnless(const Node& n) {
        value(n);
        return emit(oIfFalse);
    }
    Ptr bracketed(const char* of) {
        need("(", std::string("after '") + of + "'");
        const int  l     = now().line;
        if (isType(now()) && !sign(ahead(), "(") && !sign(ahead(), "{") && !sign(ahead(), "::")) {  // if (File f = ...): it lives as long as what follows
            if (std::strcmp(of, "do ... while") == 0) wrong("a variable cannot be declared here: declare it before the 'do'");
            Type              t = type();
            const std::string n = declarator(t);
            if (t.ref || !at("=")) wrong("a variable in the condition of '" + std::string(of) + "' needs its value at once: " + of + " (" + nameOf(t) + " " + n + " = ...)");
            ++i_;
            Ptr e = assignment();
            if (t.base == cArray) t = e->type, t.ref = false;
            if (t.base == cChars && e->type.chars()) t = e->type;
            Symbol s;
            s.where = Symbol::Local, s.at = locals_++, s.type = t;
            value(*kept(std::move(e), t)), emit(oSetLocal, s.at);
            scopes_.back()[n] = s;
            need(")", std::string("after the condition of '") + of + "'");
            Ptr v  = make(Is::Local, l, t);
            v->a   = s.at, v->name = n;
            return condition(std::move(v));
        }
        const bool meant = at("(") && t_[closing(i_) + 1].text == ")";  // if ((c = next())) says that it is no mistake
        Ptr        e     = expression();
        if (e->is == Is::Assign && at(")") && !meant) throw Oops{l, "this gives a value; to compare, write == (if it is meant like this: a second pair of brackets around it)"};
        need(")", std::string("after the condition of '") + of + "'");
        return condition(std::move(e));
    }
    // for (int v : list)
    bool goesThrough() const {
        size_t k = i_;
        while (t_[k].kind != Tok::End && !(t_[k].kind == Tok::Sign && (t_[k].text == ";" || t_[k].text == ":" || t_[k].text == "?" || t_[k].text == ")"))) ++k;
        return t_[k].text == ":" && t_[k].kind == Tok::Sign;
    }
    void each(int l) {
        scopes_.emplace_back();
        Type              t = type();
        const std::string n = declarator(t);
        need(":", "after the name in 'for'");
        Ptr of = expression();
        need(")", "at the end of 'for (...'");
        if (!of->type.array()) throw Oops{l, "what stands after the ':' must be an array"};
        if (of->type.dims[0] < 0) throw Oops{l, "how long this array is, is not known here: for (int i = 0; i < length; i++)"};
        const int list_ = locals_++, at_ = locals_++, var = locals_++, length = of->type.dims[0];
        const Type whole   = of->type;
        Type       element = whole;
        element.dims.erase(element.dims.begin());
        value(*of), emit(oSetLocal, list_);
        constant(Value::of(0)), emit(oSetLocal, at_);
        const int again = next();
        emit(oLocal, at_), constant(Value::of(length)), emit(oOrder, 0, 0, kLess, int_);
        const int out = emit(oIfFalse);
        const bool refers = t.ref;
        Ptr        array = make(Is::Local, l, whole), index = make(Is::Local, l, plain(int_));
        array->a = list_, index->a = at_;
        Ptr one_ = make(Is::Element, l, element, std::move(array), std::move(index));
        if (t.base == cArray || t.array() || element.array()) t = element;  // auto
        Symbol s;
        if (refers && !element.held()) {  // for (int& v : list)
            if (t.base != element.base) throw Oops{l, "the elements of this array have another type than '" + n + "'"};
            s.where = Symbol::Alias, s.type = element, s.as = std::shared_ptr<Node>(std::move(one_));
        } else {
            t.ref = refers;
            value(refers || t.fixed ? *to(std::move(one_), t) : *kept(std::move(one_), t));
            emit(oSetLocal, var);
            s.where = Symbol::Local, s.at = var, s.type = t;
        }
        scopes_.back()[n] = s;
        loops_.push_back({false, {}, {}, {}, -1});
        one();
        const Loop k = std::move(loops_.back());
        loops_.pop_back();
        for (int j : k.again) land(j);
        line_ = l;
        emit(oLocal, at_), constant(Value::of(1)), emit(oArith, 0, 0, kAdd, cI32), emit(oSetLocal, at_);
        emit(oJump, again);
        land(out);
        for (int j : k.ends) land(j);
        scopes_.pop_back();
    }
    void one() {  // a statement that has its own scope, such as the body of an if without { }
        scopes_.emplace_back();
        statement();
        scopes_.pop_back();
    }
    void statement() {
        const int   l = now().line;
        const Level deeper(blocks_, 200, l);
        line_         = l;
        if (at("{")) return block();
        if (take(";")) return;
        if (takeWord("if")) {
            scopes_.emplace_back();
            std::vector<int> ends;
            while (true) {  // if, else if, else if ... else
                const int no = jumpUnless(*bracketed("if"));
                if (at(";") && !(ahead().text == "else")) wrong("this ';' ends the 'if' before it has begun");
                one();
                if (!takeWord("else")) {
                    land(no);
                    break;
                }
                ends.push_back(emit(oJump));
                land(no);
                line_ = now().line;
                if (takeWord("if")) continue;
                one();
                break;
            }
            for (int j : ends) land(j);
            scopes_.pop_back();
            return;
        }
        if (takeWord("while")) {
            const int again = next();
            scopes_.emplace_back();
            Ptr       c     = bracketed("while");
            Value     v;
            const int out = constant(*c, v) && v.real() != 0.0 ? -1 : jumpUnless(*c);
            loops_.push_back({false, {}, {}, {}, -1});
            one();
            const Loop k = std::move(loops_.back());
            loops_.pop_back(), scopes_.pop_back();
            for (int j : k.again) code_->ins[static_cast<size_t>(j)].a = again;
            line_ = l;
            emit(oJump, again);
            if (out >= 0) land(out);
            for (int j : k.ends) land(j);
            return;
        }
        if (takeWord("do")) {
            const int again = next();
            loops_.push_back({false, {}, {}, {}, -1});
            one();
            const Loop k = std::move(loops_.back());
            loops_.pop_back();
            for (int j : k.again) land(j);
            if (!takeWord("while")) wrong("after 'do { ... }' there must be 'while (...)'");
            value(*bracketed("do ... while"));
            emit(oIfTrue, again);
            need(";", "after 'do { ... } while (...)'");
            for (int j : k.ends) land(j);
            return;
        }
        if (takeWord("for")) {
            need("(", "after 'for'");
            if (goesThrough()) return each(l);
            scopes_.emplace_back();
            if (!take(";")) {
                if (declares()) declaration(false);
                else value(*expression(), false), need(";", "after the beginning of 'for'");
            }
            const int again = next();
            int       out   = -1;
            if (!at(";")) out = jumpUnless(*condition(expression()));
            need(";", "after the condition of 'for'");
            Ptr more = at(")") ? nullptr : expression();
            need(")", "at the end of 'for (...'");
            loops_.push_back({false, {}, {}, {}, -1});
            one();
            const Loop k = std::move(loops_.back());
            loops_.pop_back();
            for (int j : k.again) land(j);
            line_ = l;
            if (more) value(*more, false);
            emit(oJump, again);
            if (out >= 0) land(out);
            for (int j : k.ends) land(j);
            scopes_.pop_back();
            return;
        }
        if (takeWord("switch")) {
            need("(", "after 'switch'");
            Ptr e = expression();
            need(")", "after the value of 'switch'");
            if (!e->type.whole()) throw Oops{l, "'switch' needs a whole number"};
            const int keep = locals_++;
            value(*to(std::move(e), plain(cI64)));
            emit(oSetLocal, keep);
            const int choose = emit(oJump);
            loops_.push_back({true, {}, {}, {}, -1});
            block();
            Loop k = std::move(loops_.back());
            loops_.pop_back();
            k.ends.push_back(emit(oJump));
            land(choose);
            line_ = l;
            for (const auto& [v, at_] : k.cases) {
                emit(oLocal, keep), constant(Value::of(v)), emit(oOrder, 0, 0, kEqual, cI64);
                emit(oIfTrue, at_);
            }
            if (k.otherwise >= 0) emit(oJump, k.otherwise);
            for (int j : k.ends) land(j);
            for (int j : k.again) {  // 'continue' in a switch means the loop around it
                if (loops_.empty()) throw Oops{l, "'continue' can only stand in a loop"};
                loops_.back().again.push_back(j);
            }
            return;
        }
        if (word("case") || word("default")) {
            const bool other = word("default");
            ++i_;
            if (loops_.empty() || !loops_.back().isSwitch) throw Oops{l, "'case' can only stand in a 'switch'"};
            if (other) loops_.back().otherwise = next();
            else {
                Value v, last;
                if (!constant(*ternary(), v) || v.t == Value::tFloat) throw Oops{l, "a 'case' needs a whole number that is known beforehand"};
                last = v;
                if (take("...") && (!constant(*ternary(), last) || last.t == Value::tFloat || last.i < v.i || last.i - v.i > 1000)) throw Oops{l, "'case 1 ... 5:' needs two whole numbers, and at most 1000 between them"};
                for (long long k = v.i; k <= last.i; ++k) {
                    for (const auto& c : loops_.back().cases)
                        if (c.first == k) throw Oops{l, "there are two cases with the value " + std::to_string(k)};
                    loops_.back().cases.emplace_back(k, next());
                }
            }
            need(":", other ? "after 'default'" : "after the value of 'case'");
            return;
        }
        if (word("break") || word("continue")) {
            const bool end = word("break");
            ++i_;
            if (loops_.empty()) throw Oops{l, std::string("'") + (end ? "break" : "continue") + "' can only stand in a loop" + (end ? " or a switch" : "")};
            const int j = emit(oJump);
            (end ? loops_.back().ends : loops_.back().again).push_back(j);
            need(";", end ? "after 'break'" : "after 'continue'");
            return;
        }
        if (takeWord("return")) {
            const bool gives = function_->gives.base != cVoid;
            if (at(";")) {
                if (gives) throw Oops{l, "'" + function_->name + "' must give back a value: return ...;"};
                if (function_->makes) emit(oLocal, 0);
                else constant(Value::of(0));
            } else if (at("{")) {
                Type t = function_->gives;
                value(*braces(t));
            } else {
                Ptr e = expression();
                if (!gives) throw Oops{l, "'" + function_->name + "' is void: it gives back nothing"};
                const bool mine = e->is == Is::Local && !e->type.ref;  // (a variable of the function's own ends with it: no copy is needed)
                value(mine ? *to(std::move(e), function_->gives) : *kept(std::move(e), function_->gives));
            }
            emit(oReturn);
            need(";", "after 'return'");
            return;
        }
        if (word("else")) wrong("this 'else' has no 'if' (is there a ';' too many, or are { } missing?)");
        if (takeWord("delete")) {  // (what nobody knows any more is gone by itself)
            if (take("[")) need("]", "after 'delete ['");
            Ptr e = expression();
            if (!points(e->type) && !e->type.array()) throw Oops{l, "'delete' needs a pointer"};
            value(*e, false);
            need(";", "at the end of the line");
            return;
        }
        if (word("goto") || word("try") || word("throw") || word("template") || word("typedef") || word("using")) wrong("'" + now().text + "' is not supported here");
        if (declares()) return declaration(false);
        if (now().kind == Tok::Name && ahead().kind == Tok::Name && !word("new") && !symbol(now().text)) unknown(name(), l, false);
        Ptr e = expression();
        if (now().kind == Tok::Name && e->is == Is::Global) throw Oops{l, "two names stand side by side: '" + e->name + "' and '" + now().text + "'"};
        need(";", "at the end of the line");
        if (e->is == Is::Order && e->a == kEqual) throw Oops{l, "this only compares; to give a value, write a single ="};
        if (e->is == Is::Function) throw Oops{l, "brackets are missing after the name of the function: name();"};
        value(*e, false);
    }
    // The beginning of an object: its class's own members, after those of the class that it extends.
    void begin(const Function& f) {
        const Shape&                  c = *f.cls;
        std::map<std::string, size_t> values;  // what stands behind the ':'
        const int                     l = f.line;
        if (f.init) {
            i_ = f.init;
            do {
                const int         k = now().line;
                const std::string n = name();
                const bool        mine = std::any_of(c.fields.begin(), c.fields.end(), [&](const Shape::Field& x) { return x.name == n; });
                if (!mine && n != c.name && !(c.base && n == c.base->name)) throw Oops{k, "the class '" + c.name + "' has no member '" + n + "' of its own"};
                if (!values.emplace(n, i_).second) throw Oops{k, "'" + n + "' is given two values"};
                i_ = closing(i_) + 1;
            } while (take(","));
        }
        const auto other = [&](const Shape* of, const std::string& n) {  // another constructor, for the same object
            std::vector<Ptr> args;
            if (const auto it = values.find(n); it != values.end()) {
                const char* const end = t_[it->second].text == "(" ? ")" : "}";
                i_   = it->second + 1;
                args = arguments(end);
            }
            const Function* any = nullptr;
            const Function* g   = choose("", of, seen(args), &any);
            if (!g && any) unsuited(*any, std::move(args), l);
            if (g) value(*callOf(*g, self(l), std::move(args), l, true), false);
        };
        if (values.count(c.name)) return other(&c, c.name);  // Button() : Button(2) {}
        if (c.base) other(c.base, c.base->name);
        for (const Shape::Field& x : c.fields) {
            Type t = x.type;
            Ptr  v;
            line_ = l;
            if (const auto it = values.find(x.name); it != values.end()) {
                i_ = it->second;
                v  = beginning(t);
            } else if (x.value) {  // int pin = 5; (the constructor's parameters do not count there)
                std::vector<std::map<std::string, Symbol>> mine(std::make_move_iterator(scopes_.begin() + 1), std::make_move_iterator(scopes_.end()));
                scopes_.resize(1), scopes_.emplace_back();
                i_ = x.value;
                v  = initial(t);
                scopes_.resize(1);
                scopes_.insert(scopes_.end(), std::make_move_iterator(mine.begin()), std::make_move_iterator(mine.end()));
            } else {
                if (t.ref) throw Oops{l, "the reference '" + x.name + "' must be told what it refers to: " + c.name + "(...) : " + x.name + "(...) { }"};
                v = empty(t, x.line);
            }
            value(*v), emit(oLocal, 0), emit(oSetAttr, x.id);
        }
    }
    void body(Function& f) {
        Code c;
        const bool object_ = f.cls && !f.still;  // it is given an object first
        c.name       = f.cls && !f.makes ? f.cls->name + "::" + f.name : f.name;
        c.params     = static_cast<int>(f.takes.size()) + object_;
        Code* const outer = code_;
        const int   slots = locals_;
        code_ = &c, locals_ = object_, function_ = &f, inside_ = f.cls;
        scopes_.emplace_back();
        for (size_t i = 0; i < f.takes.size(); ++i) {
            Symbol s;
            s.where = Symbol::Local, s.type = f.takes[i], s.at = locals_++;
            if (inBox(f.names[i], s.type)) line_ = f.line, emit(oLocal, s.at), native(nBox, 1), emit(oSetLocal, s.at), s.type.ref = true;
            if (!f.names[i].empty()) scopes_.back()[f.names[i]] = s;
        }
        if (f.makes) begin(f);
        i_ = f.from;
        if (f.from) block();
        scopes_.pop_back();
        line_ = f.from ? t_[i_ - 1].line : f.line;
        if (f.makes) emit(oLocal, 0);
        else constant(f.gives.number() || f.gives.base == cVoid ? (f.gives.broken() ? Value::of(0.0) : Value::of(0)) : f.gives.text() ? m_.str("") : Value::none());
        emit(oReturn);
        c.locals = locals_;
        code_ = outer, locals_ = slots, function_ = nullptr, inside_ = nullptr;
        m_.program.code[static_cast<size_t>(f.code)] = std::move(c);
    }

    Machine&                                   m_;
    std::vector<Token>                         t_;
    std::set<std::string>                      includes_;
    std::vector<const Book*>                   books_;
    std::map<std::string, CType>               enums_;
    std::map<std::string, std::unique_ptr<Shape>> shapes_;
    std::map<std::string, Type>                typedefs_;
    std::map<const Shape*, Value>              plans_;
    std::map<size_t, Done>                     done_;   // by where it begins
    std::set<std::string>                      announced_;  // extern: not written yet
    std::map<size_t, Type>                     tails_;  // the variables behind a struct: struct { ... } a, b;
    std::set<std::string>                      addressed_;  // names of variables whose address is taken somewhere
    const Shape*                               inside_ = nullptr;
    bool                                       starred_ = false;  // the last declarator had a star
    size_t                                     i_ = 0;
    CType                                      int_, double_, char_;
    bool                                       mixed_ = false;  // some arrays are seen as if they were of another type
    std::set<std::string>                      roomy_;          // the names of char* that lead to memory of their own
    int                                        where_ = 0, second_ = 0;  // which kind of board it is; the program of its second core
    std::vector<Function>                      functions_;
    std::vector<std::map<std::string, Symbol>> scopes_;
    std::vector<Loop>                          loops_;
    Function*                                  function_ = nullptr;
    Code*                                      code_     = nullptr;
    int                                        line_ = 1, locals_ = 0, hidden_ = 0, depth_ = 0, signs_ = 0, blocks_ = 0;
    static constexpr int                       kMostBrackets = 120;
};

}  // namespace

bool compileSketch(const std::string& text, Machine& m, ScriptError& error) {
    try {
        Reader             r(m);
        std::vector<Token> t = r.read(text);
        t.erase(std::remove_if(t.begin(), t.end(), [](const Token& k) { return k.kind == Tok::Name && (k.text == "IRAM_ATTR" || k.text == "ICACHE_RAM_ATTR" || k.text == "inline" || k.text == "register"); }), t.end());
        Translator(m, std::move(t), r).program();
        return true;
    } catch (const Oops& o) {
        error = m.told(o.line, o.text);
        return false;
    }
}

}  // namespace ckt
