// =============================================================================
//  circuit/sketch.cpp  -  translates Arduino's C++ into the machine's instructions
// =============================================================================
//  C++ knows the type of everything beforehand, and so does this translator: an int
//  of an Uno has 16 bits and overflows at 32767, unsigned numbers begin again at 0,
//  7 / 2 is 3, and a byte is a byte. It reads the program twice: first for the names
//  of all functions (Arduino lets them be used before they are written), then for
//  their contents.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

namespace ckt {
namespace {

struct Oops {
    int         line;
    std::string text;
};

// ---- Words -----------------------------------------------------------------------------------------------------------------
enum class Tok { End, Name, Whole, Broken, Char, Text, Sign };
struct Token {
    Tok         kind;
    int         line;
    std::string text;
    long long   whole    = 0;
    double      broken   = 0.0;
    bool        isLong   = false, isUnsigned = false, based = false, isLongLong = false;
};
struct Macro {
    bool                     takes = false;
    std::vector<std::string> names;
    std::vector<Token>       body;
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
    std::vector<Token> read(const std::string& s) {
        int               line = 1;
        size_t            i    = 0;
        bool              fresh = true;
        std::vector<bool> live{true};  // of #ifdef ... #endif
        std::vector<Token> out;
        while (i < s.size()) {
            const char c = s[i];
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
                directive(d, line, live);
                continue;
            }
            fresh = false;
            const size_t was = out.size();
            next(s, i, line, out);
            if (std::find(live.begin(), live.end(), false) != live.end()) out.resize(was);
        }
        std::vector<Token> all;
        expand(out, all, 0);
        all.push_back({Tok::End, line, ""});
        return all;
    }
    std::set<std::string> includes;

private:
    void directive(const std::string& d, int line, std::vector<bool>& live) {
        size_t i = 1;
        auto   word = [&] {
            while (i < d.size() && (d[i] == ' ' || d[i] == '\t')) ++i;
            std::string w;
            while (i < d.size() && (isLetter(d[i]) || isDigit(d[i]))) w += d[i++];
            return w;
        };
        const std::string what = word();
        if (what == "ifdef" || what == "ifndef") return live.push_back((macros_.count(word()) > 0) == (what == "ifdef"));
        if (what == "if") throw Oops{line, "#if is not supported here (#ifdef is)"};
        if (what == "else" || what == "endif") {
            if (live.size() < 2) throw Oops{line, "#" + what + " without #ifdef"};
            if (what == "else") live.back() = !live.back();
            else live.pop_back();
            return;
        }
        if (std::find(live.begin(), live.end(), false) != live.end()) return;
        if (what == "include") {
            const size_t a = d.find_first_of("<\""), b = d.find_first_of(">\"", a + 1);
            if (a == std::string::npos || b == std::string::npos) throw Oops{line, "the name of the library is missing: #include <Servo.h>"};
            const std::string name = d.substr(a + 1, b - a - 1);
            static const std::set<std::string> kKnown = {"Arduino.h", "Servo.h", "ESP32Servo.h", "math.h", "stdint.h", "stdlib.h", "string.h", "stdio.h", "avr/pgmspace.h"};
            if (!kKnown.count(name)) throw Oops{line, "the library " + name + " is not simulated (Servo.h is)"};
            includes.insert(name);
        } else if (what == "define") {
            const std::string name = word();
            Macro             m;
            if (i < d.size() && d[i] == '(') {
                m.takes = true;
                ++i;
                while (true) {
                    const std::string p = word();
                    if (!p.empty()) m.names.push_back(p);
                    while (i < d.size() && d[i] == ' ') ++i;
                    if (i < d.size() && d[i++] == ',') continue;
                    break;
                }
            }
            int l = line;
            while (i < d.size()) {
                if (d[i] == ' ' || d[i] == '\t' || d[i] == '\r') ++i;
                else if (d.compare(i, 2, "/*") == 0) i = d.find("*/", i) == std::string::npos ? d.size() : d.find("*/", i) + 2;
                else next(d, i, l, m.body);
            }
            if (!m.body.empty() && m.body.back().kind == Tok::Sign && m.body.back().text == ";") throw Oops{line, "a #define does not end with a ';' (it would be put in wherever " + name + " stands)"};
            macros_[name] = m;
        } else if (what == "undef") {
            macros_.erase(word());
        } else if (what != "pragma" && !what.empty()) {
            throw Oops{line, "#" + what + " is not supported here"};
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
        static const char* const kSigns[] = {"...", "<<=", ">>=", "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "++", "--", "::", "->",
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
            if (it == macros_.end() || (it->second.takes && !(i + 1 < in.size() && in[i + 1].text == "(" && in[i + 1].kind == Tok::Sign))) {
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
                    if (t == "," && open == 1) args.emplace_back();
                    else args.back().push_back(in[i]);
                }
            }
            std::vector<Token> body;
            for (const Token& t : m.body) {
                const auto p = t.kind == Tok::Name ? std::find(m.names.begin(), m.names.end(), t.text) : m.names.end();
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
    std::map<std::string, Macro> macros_;
    size_t                       expanded_ = 0;
};

// ---- Types --------------------------------------------------------------------------------------------------------------------------
struct Type {
    CType            base = cVoid;
    std::vector<int> dims;           // of an array; -1: as long as what it is given
    bool             fixed = false;  // const
    bool array() const { return !dims.empty(); }
    bool number() const { return dims.empty() && base >= cBool && base <= cF64; }
    bool broken() const { return dims.empty() && (base == cF32 || base == cF64); }
    bool whole() const { return number() && !broken(); }
    bool text() const { return dims.empty() && (base == cString || base == cChars); }
    bool chars() const { return dims.size() == 1 && (base == cSChar || base == cUChar); }  // char name[20]
};
int  bytesOf(CType t) { return t <= cU8 ? 1 : t <= cU16 ? 2 : t <= cU32 || t == cF32 ? 4 : 8; }
bool isCharacter(CType t) { return t == cSChar || t == cUChar; }
bool isUnsigned(CType t) { return t == cUChar || t == cU8 || t == cU16 || t == cU32 || t == cU64 || t == cBool; }
const char* nameOf(CType t) {
    static const char* const k[] = {"void", "bool", "char", "char", "int8_t", "byte", "int", "unsigned int", "long", "unsigned long", "long long", "unsigned long long", "float", "double", "String", "char text", "Servo", "Serial"};
    return k[t];
}
std::string nameOf(const Type& t) { return (t.array() ? "an array of " : "") + std::string(nameOf(t.base)); }

// ---- The tree of an expression ----------------------------------------------------------------------------------------------------------
enum class Is { Const, Local, Global, Function, Cast, Arith, Order, And, Or, Not, Choose, Assign, Change, Step, Element, Native, Call, Method, Comma };
struct Node;
using Ptr = std::unique_ptr<Node>;
struct Node {
    Is               is;
    int              line;
    Type             type;
    int              a = 0;      // a slot, a name, an operator, a function
    int              b = 0;      // of Change: the type that it is reckoned in; of Step: 1 up, -1 down
    bool             before = false;  // of Step: ++x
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
    enum Where { Local, Global, Constant } where = Local;
    Type  type;
    int   at = 0;
    Value value;
};
struct Function {
    std::string              name;
    Type                     gives;
    std::vector<Type>        takes;
    std::vector<std::string> names;
    std::vector<Ptr>         otherwise;  // the values of parameters that may be left out
    int                      code = 0, line = 0;
};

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
                          CKT_MATH("degrees", x * 57.29577951308232)};
const Named kMathTwo[] = {CKT_MATH("pow", std::pow(x, y)), CKT_MATH("atan2", std::atan2(x, y)), CKT_MATH("fmod", std::fmod(x, y)), CKT_MATH("hypot", std::hypot(x, y))};
#undef CKT_MATH
Did nRoundOff(Call& c) { return c.give(Value::of(std::round(c.pos[0].real()))); }
Did nRound(Call& c) { return c.give(Value::of(static_cast<long long>(std::floor(std::fabs(c.pos[0].real()) + 0.5)) * (c.pos[0].real() < 0.0 ? -1 : 1))); }
Did nIsnan(Call& c) { return c.give(Value::of(std::isnan(c.pos[0].real()) ? 1 : 0)); }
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
Did nServo(Call& c) { return c.give(newGadget(c.m, "Servo")); }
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
std::vector<Value>& cells(const Value& v) { return static_cast<List*>(v.o)->v; }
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
Did tToArray(Call& c) {  // text, char array, its length
    const long long n = c.pos[2].i;
    if (n < 1) return c.nothing();
    return writeInto(c, c.pos[1], text(c.pos[0]).substr(0, static_cast<size_t>(n - 1))) ? c.nothing() : Did::Raise;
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
Did tDtostrf(Call& c) {  // value, width, decimals, char array
    char b[120];
    std::snprintf(b, sizeof b, "%*.*f", static_cast<int>(std::clamp(c.pos[1].i, -80ll, 80ll)), static_cast<int>(std::clamp(c.pos[2].i, 0ll, 20ll)), c.pos[0].real());
    return writeInto(c, c.pos[3], b) ? c.give(c.m.str(b)) : Did::Raise;
}
template <int Which>
Did tIs(Call& c) {
    const long long k = c.pos[0].i;
    const bool      digit = k >= '0' && k <= '9', letter = (k | 32) >= 'a' && (k | 32) <= 'z';
    return c.give(Value::of((Which == 0 ? digit : Which == 1 ? letter : Which == 2 ? digit || letter : k == ' ' || (k >= 9 && k <= 13)) ? 1 : 0));
}

// What functions take and give: i int, l long, u unsigned long, d a number with decimals, s a text, c a character or text, b a char array to
// write into, f the name of a function, * anything; after a | what may be left out.
struct Known {
    const char* name;
    CType       gives;  // cVoid: nothing; cArray: an int as wide as the board's
    const char* takes;
    NativeFn    fn;     // null: one of gadgets.cpp
};
const Known kFunctions[] = {
    {"pinMode", cVoid, "ii", nullptr}, {"digitalWrite", cVoid, "ii", nullptr}, {"digitalRead", cArray, "i", nullptr}, {"analogRead", cArray, "i", nullptr}, {"analogWrite", cVoid, "ii", nullptr},
    {"dacWrite", cVoid, "ii", nullptr}, {"tone", cVoid, "iu|u", nullptr}, {"noTone", cVoid, "i", nullptr}, {"pulseIn", cU32, "ii|u", nullptr}, {"delay", cVoid, "u", nullptr},
    {"delayMicroseconds", cVoid, "u", nullptr}, {"millis", cU32, "", nullptr}, {"micros", cU32, "", nullptr}, {"random", cI32, "l|l", nullptr}, {"randomSeed", cVoid, "u", nullptr},
    {"digitalPinToInterrupt", cArray, "i", nullptr}, {"attachInterrupt", cVoid, "ifi", nullptr}, {"detachInterrupt", cVoid, "i", nullptr}, {"noInterrupts", cVoid, "", nullptr},
    {"interrupts", cVoid, "", nullptr}, {"yield", cVoid, "", nullptr}, {"analogReference", cVoid, "i", nullptr}, {"analogReadResolution", cVoid, "i", nullptr},
    {"analogWriteResolution", cVoid, "i", nullptr}, {"ledcAttach", cBool, "idi", nullptr}, {"ledcWrite", cBool, "iu", nullptr},
    {"map", cI32, "lllll", nMap}, {"round", cI32, "d", nRound}, {"isnan", cBool, "d", nIsnan}, {"bitRead", cArray, "ui", nBit},
    {"strcpy", cChars, "bs", tInto<0>}, {"strcat", cChars, "bs", tInto<1>}, {"strncpy", cChars, "bsu", tInto<2>}, {"strncat", cChars, "bsu", tInto<3>}, {"dtostrf", cChars, "diib", tDtostrf},
    {"strlen", cArray, "s", tLength}, {"strcmp", cArray, "ss", tCompare}, {"strncmp", cArray, "ssu", tCompareSome}, {"atoi", cArray, "s", tToInt}, {"atol", cI32, "s", tToInt}, {"atof", cF64, "s", tToFloat},
    {"isDigit", cBool, "i", tIs<0>}, {"isAlpha", cBool, "i", tIs<1>}, {"isAlphaNumeric", cBool, "i", tIs<2>}, {"isSpace", cBool, "i", tIs<3>}, {"isdigit", cBool, "i", tIs<0>}};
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
    {"toCharArray", cVoid, "bu", tToArray, false}, {"setCharAt", cString, "ii", tPut, true}, {"concat", cString, "*", tJoin, true}, {"reserve", cString, "i", tSame, false}};
struct ThingMethod {
    CType       of;
    const char* name;
    CType       gives;
    const char* takes;
};
const ThingMethod kThingMethods[] = {
    {cServo, "attach", cArray, "i|ii"}, {cServo, "write", cVoid, "i"}, {cServo, "writeMicroseconds", cVoid, "i"}, {cServo, "read", cArray, ""}, {cServo, "detach", cVoid, ""}, {cServo, "attached", cBool, ""},
    {cSerial, "begin", cVoid, "u"}, {cSerial, "print", cVoid, "|*i"}, {cSerial, "println", cVoid, "|*i"}, {cSerial, "write", cVoid, "*"}, {cSerial, "available", cArray, ""}, {cSerial, "read", cArray, ""},
    {cSerial, "readBytes", cArray, "bu"}, {cSerial, "readBytesUntil", cArray, "ibu"}, {cSerial, "peek", cArray, ""}, {cSerial, "readString", cString, ""}, {cSerial, "readStringUntil", cString, "i"}, {cSerial, "parseInt", cI32, ""}, {cSerial, "parseFloat", cF32, ""},
    {cSerial, "flush", cVoid, ""}, {cSerial, "setTimeout", cVoid, "u"}, {cSerial, "end", cVoid, ""}, {cSerial, "printf", cVoid, "s"}};

const struct {
    const char* name;
    double      number;
    CType       type;  // cArray: int
} kConstants[] = {{"HIGH", 1, cArray}, {"LOW", 0, cArray}, {"INPUT", 0, cArray}, {"OUTPUT", 1, cArray}, {"INPUT_PULLUP", 2, cArray}, {"INPUT_PULLDOWN", 3, cArray}, {"CHANGE", 1, cArray}, {"FALLING", 2, cArray},
                  {"RISING", 3, cArray}, {"true", 1, cBool}, {"false", 0, cBool}, {"PI", 3.1415926535897932, cF64}, {"HALF_PI", 1.5707963267948966, cF64}, {"TWO_PI", 6.283185307179586, cF64},
                  {"DEG_TO_RAD", 0.017453292519943295, cF64}, {"RAD_TO_DEG", 57.29577951308232, cF64}, {"HEX", 16, cArray}, {"DEC", 10, cArray}, {"OCT", 8, cArray}, {"BIN", 2, cArray},
                  {"DEFAULT", 1, cArray}, {"INTERNAL", 3, cArray}, {"EXTERNAL", 0, cArray}, {"NULL", 0, cArray}};

// ---- The translator ----------------------------------------------------------------------------------------------------------------------------
class Translator {
public:
    Translator(Machine& m, std::vector<Token> t, std::set<std::string> includes) : m_(m), t_(std::move(t)), includes_(std::move(includes)) {
        int_    = m.pace.intBits == 16 ? cI16 : cI32;
        double_ = m.pace.intBits == 16 ? cF32 : cF64;  // an AVR's double is a float
        char_   = m.pace.intBits == 16 ? cSChar : cUChar;
    }
    void program() {
        scopes_.emplace_back();
        signatures();
        m_.program.code.resize(1 + functions_.size());
        Code start;
        start.name = "the beginning";
        code_      = &start;
        native(nSerial, 0), emit(oSetGlobal, m_.name("Serial"));
        i_ = 0;
        while (now().kind != Tok::End) {
            if (take(";")) continue;
            if (isFunction()) body();
            else declaration(true);
        }
        for (const char* must : {"setup", "loop"})
            if (!find(must)) throw Oops{1, std::string("a sketch needs a function 'void ") + must + "()'"};
        code_ = &start;
        line_ = find("setup")->line;
        emit(oCallFn, find("setup")->code), emit(oPop);
        const int again = next();
        line_           = find("loop")->line;
        emit(oCallFn, find("loop")->code), emit(oPop), emit(oJump, again);
        start.locals          = locals_;
        m_.program.code[0]    = std::move(start);
    }

private:
    // ---- Reading
    const Token& now() const { return t_[i_]; }
    const Token& ahead(size_t k = 1) const { return t_[std::min(i_ + k, t_.size() - 1)]; }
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
        static const std::set<std::string> kWords = {"if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue", "return", "const", "static", "struct", "class", "enum", "int", "void"};
        if (now().kind != Tok::Name) wrong("a name is missing; there is " + here() + " instead");
        if (kWords.count(now().text)) wrong("'" + now().text + "' is a word of C++'s own and cannot be a name");
        return t_[i_++].text;
    }

    // ---- Types
    bool isType(const Token& t) const {
        static const std::set<std::string> kTypes = {"void", "bool", "boolean", "char", "byte", "int", "word", "short", "long", "float", "double", "String", "size_t", "unsigned", "signed", "const",
                                                     "constexpr", "static", "volatile", "uint8_t", "int8_t", "uint16_t", "int16_t", "uint32_t", "int32_t", "uint64_t", "int64_t", "Servo", "auto", "PROGMEM",
                                                     "__FlashStringHelper"};
        return t.kind == Tok::Name && (kTypes.count(t.text) || enums_.count(t.text)) && !symbol(t.text);  // (a variable may hide a type)
    }
    Type type(bool* still = nullptr) {  // still: 'static' was found
        Type t;
        int  longs = 0, sign = 0;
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
                sign = s == "unsigned" ? 1 : -1;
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
            if (known || !isType(now())) break;
            known = true;
            if (s == "int") isInt = true;
            else if (s == "char" || s == "__FlashStringHelper") isChar = true;
            else if (enums_.count(s)) base = enums_[s];
            else if (s == "bool" || s == "boolean") base = cBool;
            else if (s == "byte" || s == "uint8_t") base = cU8;
            else if (s == "int8_t") base = cI8;
            else if (s == "word") base = unsignedOf(int_);
            else if (s == "size_t") base = unsignedOf(int_);
            else if (s == "int16_t") base = cI16;
            else if (s == "uint16_t") base = cU16;
            else if (s == "int32_t") base = cI32;
            else if (s == "uint32_t") base = cU32;
            else if (s == "int64_t") base = cI64;
            else if (s == "uint64_t") base = cU64;
            else if (s == "float") base = cF32;
            else if (s == "double") base = double_;
            else if (s == "String") base = cString;
            else if (s == "auto") base = cArray;
            else if (s == "Servo") {
                if (includes_.empty()) wrong("the program needs #include <Servo.h> for a Servo");
                base = cServo;
            }
            t.base = base;
        }
        if (isChar) t.base = sign == 1 ? cU8 : sign ? cI8 : char_;
        else if (longs > 0) t.base = longs > 1 ? (sign == 1 ? cU64 : cI64) : sign == 1 ? cU32 : cI32;
        else if (isShort) t.base = sign == 1 ? cU16 : cI16;
        else if (isInt || (!known && sign != 0)) t.base = sign == 1 ? unsignedOf(int_) : int_;
        else if (!known) wrong("a type is missing (int, float, bool ...); there is " + here() + " instead");
        return t;
    }
    static CType unsignedOf(CType t) { return t == cI8 ? cU8 : t == cI16 ? cU16 : t == cI32 ? cU32 : t == cI64 ? cU64 : t; }
    // Stars, brackets: 'const char* name', 'int name[4]'. The name has been read when it returns. An array that a function takes ('int name[]',
    // 'int* name') is that of its caller; a const char* is a text.
    std::string declarator(Type& t, bool parameter = false) {
        if (at("&") && !t.fixed) wrong("references (&) are not supported here, apart from 'const String&' and the like");
        take("&");  // (what cannot be changed is as good as a copy)
        const bool points = take("*");
        if (points) {
            if (at("*")) wrong("pointers to pointers are not supported here");
            if (isCharacter(t.base) && (t.fixed || !parameter)) t.base = cChars, t.fixed = false;
            else if (!parameter) wrong("pointers are not supported here, apart from 'const char*' for a text, and 'int* name' for an array that a function takes");
        }
        while (takeWord("const")) {}
        const std::string n = parameter && now().kind != Tok::Name ? "" : name();
        if (points && t.base != cChars) t.dims.push_back(-1);
        while (take("[")) {
            if (take("]")) {
                t.dims.push_back(-1);
                continue;
            }
            const int  l = now().line;
            Ptr        e = assignment();
            Value      v;
            if (!constant(*e, v) || v.t == Value::tFloat) throw Oops{l, "the length of an array must be a whole number that is known beforehand (a const int, or a number)"};
            if (v.i < 1 || v.i > 100000) throw Oops{l, "an array cannot have this length: " + std::to_string(v.i)};
            t.dims.push_back(static_cast<int>(v.i));
            need("]", "after the length of the array");
        }
        double all = 1.0;
        for (int d : t.dims) all *= std::max(1, d);
        if (all > 1e6 || t.dims.size() > 8) wrong("an array cannot have so many " + std::string(all > 1e6 ? "elements" : "dimensions"));
        if (parameter && t.fixed && t.chars()) t.base = cChars, t.fixed = false, t.dims.clear();
        while (takeWord("PROGMEM")) {}
        return n;
    }

    // ---- The first time through: which functions are there?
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
    bool isFunction() const {  // type name ( ... ) {
        size_t k = i_;
        while (isType(t_[k]) || t_[k].text == "*") ++k;
        if (k == i_ || t_[k].kind != Tok::Name || t_[k + 1].text != "(") return false;
        const size_t end = closing(k + 1);
        return t_[end + 1].text == "{" || (t_[end + 1].text == ";" && (end == k + 2 || isType(t_[k + 2])));
    }
    void signatures() {
        int depth = 0;
        for (const Token& t : t_) {  // unbalanced brackets are found best before anything else
            if (t.kind != Tok::Sign) continue;
            if (t.text == "{") ++depth;
            if (t.text == "}" && --depth < 0) throw Oops{t.line, "there is one '}' more than '{'"};
        }
        std::map<std::string, std::vector<Ptr>> announced;
        for (i_ = 0; now().kind != Tok::End;) {
            if (word("enum")) {
                size_t k = i_ + 1;
                if (t_[k].text == "class") ++k;
                if (t_[k].kind == Tok::Name) {
                    const std::string n = t_[k].text;
                    enums_[n]           = int_;
                    if (t_[k + 1].text == ":") i_ = k + 2, enums_[n] = type().base;  // enum Day : byte { ... }
                }
            }
            if (word("struct") || word("class") || word("typedef") || word("template") || word("namespace") || word("using")) wrong("'" + now().text + "' is not supported in sketches here");
            if (isType(now()) && isFunction()) {
                Function f;
                f.line  = now().line;
                f.gives = type();
                if (at("*")) f.gives = Type(), f.gives.base = cChars, ++i_;
                f.name = name();
                const size_t end = closing(i_);
                ++i_;
                while (i_ < end) {
                    if (word("void") && ahead().text == ")") {
                        ++i_;
                        break;
                    }
                    Type        t = type();
                    std::string n;
                    if (now().kind == Tok::Name || at("*") || at("&") || at("[")) n = declarator(t, true);
                    f.takes.push_back(t), f.names.push_back(n);
                    f.otherwise.push_back(take("=") ? to(ternary(), t) : nullptr);
                    if (i_ < end) need(",", "between the parameters");
                }
                i_ = end + 1;
                if (at(";")) {  // only announced; what may be left out is often said here
                    announced[f.name] = std::move(f.otherwise);
                    continue;
                }
                i_ = closing(i_) + 1;
                if (find(f.name)) throw Oops{f.line, "there are two functions with the name '" + f.name + "'"};
                f.code = static_cast<int>(functions_.size()) + 1;
                functions_.push_back(std::move(f));
                continue;
            }
            const size_t from = i_;
            while (now().kind != Tok::End && !at(";")) {
                if (at("(") || at("{") || at("[")) i_ = closing(i_);
                ++i_;
            }
            if (now().kind == Tok::End) throw Oops{t_[from].line, "this is not finished: is a ';' missing, or a function's type (void)?"};
            ++i_;
        }
        for (auto& [n, otherwise] : announced) {
            Function* f = find(n);
            for (size_t i = 0; f && i < std::min(otherwise.size(), f->otherwise.size()); ++i)
                if (!f->otherwise[i]) f->otherwise[i] = std::move(otherwise[i]);
        }
    }
    Function* find(const std::string& s) {
        for (Function& f : functions_)
            if (f.name == s) return &f;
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
    // Gives a value another type, as an assignment does.
    Ptr to(Ptr n, const Type& t) const {
        if (t.text()) n = spelled(std::move(n));
        const Type from = n->type;
        const int  line = n->line;  // (n is given away below)
        if (t.chars() && from.base == cChars && from.dims.empty()) {  // f("abc"), and f takes a char array
            n       = call(tCells, cVoid, line, list(std::move(n)));
            n->type = t;
            return n;
        }
        if (t.array() || from.array()) {
            if (t.array() && from.array() && t.base == from.base && t.dims.size() == from.dims.size()) return n;
            throw Oops{n->line, t.array() ? "an array is needed here" : "an array cannot be used as a single value: which element of it is meant? name[0] is the first"};
        }
        if (from.base == cVoid) throw Oops{n->line, "this function gives back nothing (void)"};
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
    Ptr arith(int op, Ptr a, Ptr b, int line) const {
        static const char* const kSigns[] = {"+", "-", "*", "/", "", "%", "", "&", "|", "^", "<<", ">>"};
        a = spelled(std::move(a)), b = spelled(std::move(b));
        if (op == kAdd && (a->type.base == cString || b->type.base == cString) && !a->type.array() && !b->type.array())
            return call(tJoin, cString, line, list(textOf(std::move(a)), textOf(std::move(b))));
        if (a->type.text() || b->type.text())
            throw Oops{line, op == kAdd ? "a text in quotes cannot be added to like this: begin with String(\"...\") + ..." : std::string("a text has no '") + kSigns[op] + "'"};
        if (!a->type.number() || !b->type.number()) throw Oops{line, std::string("'") + kSigns[op] + "' needs two numbers, not " + nameOf(a->type.number() ? b->type : a->type)};
        const bool  shift = op == kShl || op == kShr;
        const CType t     = shift ? promoted(a->type.base) : common(a->type.base, b->type.base);
        if (t >= cF32 && (op == kMod || op == kAnd || op == kOr || op == kXor || shift)) throw Oops{line, std::string("'") + kSigns[op] + "' needs whole numbers" + (op == kMod ? " (fmod(a, b) takes others)" : "")};
        Value zero;
        if ((op == kDiv || op == kMod) && t < cF32 && constant(*b, zero) && zero.real() == 0.0) throw Oops{line, "division by zero"};
        Ptr n = make(Is::Arith, line, plain(t), to(std::move(a), plain(t)), to(std::move(b), plain(shift ? promoted(cU8) : t)));
        n->a  = op;
        return fold(std::move(n));
    }
    Ptr order(int op, Ptr a, Ptr b, int line) const {
        a = spelled(std::move(a)), b = spelled(std::move(b));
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
    static bool holds(const Node& n) { return n.is == Is::Local || n.is == Is::Global || n.is == Is::Element; }
    void        canHold(const Node& n, int line) const {
        if (!holds(n)) throw Oops{line, n.is == Is::Const && !n.plain ? "this is a constant: it keeps its value" : "what stands before the = cannot be given a value"};
        const Node* root = &n;
        while (root->is == Is::Element) root = root->kids[0].get();
        if (root->type.fixed) throw Oops{line, "'" + root->name + "' is const: it keeps its value"};
    }
    Ptr assign(Ptr target, Ptr v, int line) const {
        canHold(*target, line);
        if (target->type.chars()) throw Oops{line, "a char array is not given a text like this: strcpy(" + (target->name.empty() ? "name" : target->name) + ", \"...\") does it"};
        if (target->type.array()) throw Oops{line, "a whole array cannot be given new values at once: its elements can, name[0] = ..."};
        if (target->is == Is::Element && target->kids[0]->type.text()) {  // a character of a text
            std::vector<Ptr> args = list(copy(*target->kids[0]), std::move(target->kids[1]), to(std::move(v), plain(char_)));
            const Type       t    = target->kids[0]->type;
            return make(Is::Assign, line, t, std::move(target->kids[0]), call(tPut, t.base, line, std::move(args)));
        }
        const Type t = target->type;
        Ptr        x = to(std::move(v), t);
        return make(Is::Assign, line, t, std::move(target), std::move(x));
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
        if (take("=")) a = assign(std::move(a), assignment(), l);
        else
            for (const auto& c : kChanges)
                if (take(c.sign)) {
                    a = change(std::move(a), c.op, assignment(), l);
                    break;
                }
        return a;
    }
    Ptr change(Ptr a, int op, Ptr b, int l) const {
        canHold(*a, l);
        if (a->type.chars()) throw Oops{l, "a char array cannot grow: use a String, or strcat()"};
        if (a->type.text()) {
            if (op != kAdd) throw Oops{l, "of these a text only has +="};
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
        if (a->type.number() && b->type.number()) {
            const CType t = a->type.base == b->type.base ? a->type.base : common(a->type.base, b->type.base);
            return make(Is::Choose, l, plain(t), condition(std::move(c)), to(std::move(a), plain(t)), to(std::move(b), plain(t)));
        }
        if (a->type.base == cVoid && b->type.base == cVoid) return make(Is::Choose, l, plain(cVoid), condition(std::move(c)), std::move(a), std::move(b));
        if (!a->type.text() || !b->type.text()) throw Oops{l, "both values of '? :' must be of the same sort"};
        const CType t = a->type.base == b->type.base ? a->type.base : cString;
        return make(Is::Choose, l, plain(t), condition(std::move(c)), std::move(a), std::move(b));
    }
    Ptr condition(Ptr n) const {
        if (n->type.number() || n->type.base == cSerial) return n;
        throw Oops{n->line, "this is neither true nor false: " + nameOf(n->type)};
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
        if (take("!")) return make(Is::Not, l, plain(cBool), condition(unary()));
        if (take("-")) {
            Ptr a = unary();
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
        if (at("&") || at("*")) wrong("pointers (& and *) are not supported here");
        if (takeWord("sizeof")) {
            const bool open = take("(");
            long long  n    = 1;
            Type       t;
            if (isType(now())) t = type();
            else {
                const Ptr of = unary();
                t            = of->type;
                if (of->is == Is::Const && t.base == cChars) t.base = char_, t.dims = {static_cast<int>(text(of->value).size()) + 1};
            }
            const bool uno = int_ == cI16;
            for (int d : t.dims) n *= d;
            if (open) need(")", "after 'sizeof(...'");
            const bool pointer = t.dims.empty() ? t.base == cChars : t.dims[0] < 0;  // (of an array that a function takes only the place is known)
            return number(Value::of(pointer ? (uno ? 2 : 4) : n * (t.base <= cF64 ? bytesOf(t.base) : t.base == cString ? (uno ? 6 : 16) : uno ? 2 : 4)), unsignedOf(int_), l);
        }
        if (at("(") && isType(ahead())) {  // (float)x
            size_t k = i_ + 1;
            while (isType(t_[k])) ++k;
            if (t_[k].text == ")" || t_[k].text == "*") {
                ++i_;
                Type t = type();
                if (take("*")) t.base = cChars;
                need(")", "after the type");
                return to(unary(), t);
            }
        }
        return postfix();
    }
    Ptr step(Ptr a, bool up, bool before, int l) const {
        canHold(*a, l);
        if (a->type.chars() || a->type.base == cChars) throw Oops{l, "a text cannot be stepped through like this: use an index, name[i]"};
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
            if (take("[")) {
                Ptr i = to(expression(), plain(int_));
                need("]", "after the index");
                if (a->type.text()) a = make(Is::Element, l, plain(char_), std::move(a), std::move(i));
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
            } else if (take(".")) {
                a = method(std::move(a), l);
            } else if (at("->")) {
                wrong("'->' is not supported here");
            } else {
                return a;
            }
        }
    }
    std::vector<Ptr> arguments() {  // after the '('
        std::vector<Ptr> args;
        while (!at(")")) {
            args.push_back(assignment());
            if (!take(",")) break;
        }
        need(")", "after the arguments, or a ',' between them");
        return args;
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
            if (*k != 'b') a = spelled(std::move(a));
            switch (*k) {
                case 'b':
                    if (!a->type.chars()) throw Oops{line, of + "() writes into a char array (char name[20];), and this is " + nameOf(a->type)};
                    canHold(*a, line);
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
                    if (a->is != Is::Function) throw Oops{a->line, of + "() needs the name of a function here, without brackets"};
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
            if (n == "write" && args.size() == 2 && args[0]->type.dims.size() == 1 && bytesOf(args[0]->type.base) == 1) {  // the first bytes of an array
                args[1] = to(std::move(args[1]), plain(cU32));
            } else if (n == "printf") {
                if (int_ == cI16) throw Oops{l, "an Uno's Serial has no printf(): print() one value after the other"};
                printable(args, 0, n, l);
            } else {
                args = suited(n, std::move(args), t.takes, l);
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
    [[noreturn]] void unknown(const std::string& n, int l, bool called) {
        std::vector<std::string> all;
        for (const auto& s : scopes_)
            for (const auto& [k, v] : s) all.push_back(k);
        for (const Function& f : functions_) all.push_back(f.name);
        for (const Known& k : kFunctions) all.push_back(k.name);
        for (const auto& k : kConstants) all.push_back(k.name);
        for (const Named& k : kMathOne) all.push_back(k.name);
        for (const char* k : {"Serial", "LED_BUILTIN", "String", "Servo", "min", "max", "abs", "constrain"}) all.push_back(k);
        for (const std::string& k : all)
            if (k != n && lowercase(k) == lowercase(n)) throw Oops{l, "'" + n + "' is not known; '" + k + "' is (capital letters count)"};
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
        if (t.kind != Tok::Name) {
            --i_;
            wrong("something is missing here; there is " + here());
        }
        const std::string& n = t.text;
        if (n == "static_cast") {
            need("<", "after 'static_cast'");
            const Type to_ = type();
            need(">", "after the type");
            need("(", "after 'static_cast<...>'");
            Ptr e = expression();
            need(")", "after what stands in the brackets");
            return to(std::move(e), to_);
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
        if (isType(t) && !enums_.count(n)) {  // int(x)
            --i_;
            const Type to_ = type();
            need("(", "after the type");
            Ptr e = expression();
            need(")", "after what stands in the brackets");
            return to(std::move(e), to_);
        }
        if (enums_.count(n) && take("::")) {
            const std::string k = name();
            if (const Symbol* s = symbol(n + "::" + k)) return number(s->value, s->type.base, l);
            throw Oops{l, "'" + n + "' has no '" + k + "'"};
        }
        if (at("(")) {
            ++i_;
            return called(n, l);
        }
        if (const Symbol* s = symbol(n)) {
            if (s->where == Symbol::Constant) return number(s->value, s->type.base, l);
            Ptr v   = make(s->where == Symbol::Local ? Is::Local : Is::Global, l, s->type);
            v->a    = s->at;
            v->name = n;
            return v;
        }
        if (const Function* f = find(n)) {
            Ptr v = make(Is::Function, l, plain(cVoid));
            v->a  = f->code;
            return v;
        }
        for (const auto& k : kConstants)
            if (n == k.name) return number(k.type == cF64 ? castTo(Value::of(k.number), double_) : Value::of(static_cast<long long>(k.number)), real(k.type), l);
        if (n == "Serial") {
            Ptr v = make(Is::Global, l, plain(cSerial));
            v->a  = m_.name(n);
            return v;
        }
        if (n.size() == 9 && n[0] == 'B' && n.find_first_not_of("01", 1) == std::string::npos) return number(Value::of(static_cast<long long>(std::strtol(n.c_str() + 1, nullptr, 2))), int_, l);  // B00100101
        const int pin = m_.pins.named(n == "LED_BUILTIN" ? "LED" : n);
        if (pin >= 0 && n != "LED") return number(Value::of(pin), int_, l);  // A0, D5
        unknown(n, l, false);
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
        if (Function* f = find(n)) {
            if (args.size() > f->takes.size()) throw Oops{l, n + "() takes " + std::to_string(f->takes.size()) + " arguments, not " + std::to_string(args.size())};
            for (size_t i = 0; i < f->takes.size(); ++i) {
                if (i < args.size()) args[i] = to(std::move(args[i]), f->takes[i]);
                else if (f->otherwise[i]) args.push_back(copy(*f->otherwise[i]));
                else throw Oops{l, n + "() needs " + std::to_string(f->takes.size()) + " arguments, not " + std::to_string(args.size())};
            }
            Ptr c  = make(Is::Call, l, f->gives);
            c->a   = f->code;
            c->kids = std::move(args);
            return c;
        }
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
        if (n == "bit" || n == "lowByte" || n == "highByte") {
            count(1);
            if (n == "bit") return arith(kShl, number(Value::of(1), cU32, l), std::move(args[0]), l);
            if (n == "highByte") args[0] = arith(kShr, std::move(args[0]), number(Value::of(8), int_, l), l);
            return to(arith(kAnd, std::move(args[0]), number(Value::of(255), int_, l), l), plain(cU8));
        }
        if (n == "bitSet" || n == "bitClear" || n == "bitWrite") {
            count(n == "bitWrite" ? 3 : 2);
            Ptr mask = arith(kShl, number(Value::of(1), cU32, l), std::move(args[1]), l), none = arith(kXor, copy(*mask), number(Value::of(0xFFFFFFFFll), cU32, l), l);
            if (n == "bitSet") return change(std::move(args[0]), kOr, std::move(mask), l);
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
        if (n == "itoa" || n == "ltoa" || n == "utoa" || n == "ultoa") {
            const CType t = n == "itoa" ? int_ : n == "utoa" ? unsignedOf(int_) : n == "ltoa" ? cI32 : cU32;
            if (args.size() == 3) args[0] = to(std::move(args[0]), plain(t));
            args = suited(n, std::move(args), "*bi", l);
            args.push_back(number(Value::of(8 * bytesOf(t)), int_, l));
            return call(tItoa, cChars, l, std::move(args));
        }
        if (n == "memset") {
            if (args.size() != 3 || args[0]->type.dims.size() != 1 || args[0]->type.base > cF64) throw Oops{l, "memset() needs an array of numbers, a byte, and how many bytes: memset(name, 0, sizeof(name))"};
            canHold(*args[0], l);
            const CType t = args[0]->type.base;
            args[1] = to(std::move(args[1]), plain(int_)), args[2] = to(std::move(args[2]), plain(cU32));
            args.push_back(number(Value::of(bytesOf(t)), int_, l)), args.push_back(number(Value::of(static_cast<int>(t)), int_, l));
            return call(tMemset, cVoid, l, std::move(args));
        }
        // The C library's functions: on an Uno all numbers with decimals are floats; elsewhere float in gives float out.
        const bool single = int_ == cI32 && n != "radians" && n != "degrees" && std::all_of(args.begin(), args.end(), [](const Ptr& a) { return a->type.dims.empty() && a->type.base == cF32; });
        auto math = [&](NativeFn fn, size_t k) {
            count(k);
            for (Ptr& a : args) a = to(std::move(a), plain(double_));
            Ptr r = call(fn, double_, l, std::move(args));
            return single ? to(std::move(r), plain(cF32)) : std::move(r);
        };
        for (const Named& k : kMathOne)
            if (n == k.name) return math(k.fn, 1);
        for (const Named& k : kMathTwo)
            if (n == k.name) return math(k.fn, 2);
        if (n == "round" && int_ == cI32) return math(nRoundOff, 1);  // (an Uno's is a macro that gives a long)
        for (const Known& k : kFunctions) {
            if (n != k.name) continue;
            args = suited(n, std::move(args), k.takes, l);
            return call(k.fn ? k.fn : arduinoFunction(n), real(k.gives), l, std::move(args));
        }
        if (symbol(n)) throw Oops{l, "'" + n + "' is a variable, not a function"};
        unknown(n, l, true);
    }

    // ---- Expressions: writing
    static bool simple(const Node& n) {  // working it out changes nothing
        return n.is != Is::Assign && n.is != Is::Change && n.is != Is::Step && n.is != Is::Call && n.is != Is::Method &&
               std::all_of(n.kids.begin(), n.kids.end(), [](const Ptr& k) { return simple(*k); });
    }
    void load(const Node& n) { emit(n.is == Is::Local ? oLocal : oGlobal, n.a); }
    void store(const Node& n) { emit(n.is == Is::Local ? oSetLocal : oSetGlobal, n.a); }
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
                if (keep) emit(oCast, n.kids[0]->type.base == cU64, 0, n.type.base);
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
                } else {
                    if (keep) emit(oDup);
                    store(t);
                }
                break;
            }
            case Is::Change: case Is::Step: {
                const Node& t     = *n.kids[0];
                const bool  step  = n.is == Is::Step, element = t.is == Is::Element;
                const CType in    = step ? promoted(t.type.base) : static_cast<CType>(n.b);
                const bool  after = step && !n.before && keep;  // x++: the old value is what counts
                const bool first  = !step && !simple(*n.kids[1]);  // a += f(): f() comes first, and may change a
                if (first) value(*n.kids[1]);
                if (element) value(*t.kids[0]), value(*t.kids[1]), emit(oDup2), emit(oElement);
                else load(t);
                if (after) {
                    emit(oDup);
                    if (element) emit(oRot4);  // the old value goes below the array and its index
                }
                if (in != t.type.base) emit(oCast, t.type.base == cU64, 0, in);
                if (step) constant(in >= cF32 ? Value::of(1.0) : Value::of(1));
                else if (first) emit(element ? oRoll4 : oSwap);
                else value(*n.kids[1]);
                line_ = n.line;
                emit(oArith, 0, 0, step ? (n.b > 0 ? kAdd : kSub) : n.a, in);
                if (in != t.type.base) emit(oCast, in == cU64, 0, t.type.base);
                if (element) {
                    emit(oRot3), emit(oSetElement);
                    if (after || !keep) emit(oPop);
                } else {
                    if (keep && !after) emit(oDup);
                    store(t);
                }
                break;
            }
            case Is::Element:
                value(*n.kids[0], keep), value(*n.kids[1], keep);
                if (keep) line_ = n.line, emit(oElement);
                if (keep && n.type.base == cUChar && n.kids[0]->type.text()) emit(oCast, 0, 0, cUChar);
                break;
            case Is::Native: case Is::Method:
                for (const Ptr& k : n.kids) value(*k);
                line_ = n.line;
                if (n.is == Is::Native) native(n.fn, static_cast<int>(n.kids.size()));
                else emit(oCallAttr, static_cast<int>(n.kids.size()) - 1, n.a);
                if (!keep) emit(oPop);
                else if (n.type.number()) emit(oCast, 0, 0, n.type.base);
                break;
            case Is::Call:
                for (const Ptr& k : n.kids) value(*k);
                line_ = n.line;
                emit(oCallFn, n.a);
                if (!keep) emit(oPop);
                break;
            case Is::Comma: value(*n.kids[0], false), value(*n.kids[1], keep); break;
        }
        line_ = was;
    }

    // ---- Variables
    const Symbol* symbol(const std::string& n) const {
        for (size_t i = scopes_.size(); i-- > 0;) {
            const auto it = scopes_[i].find(n);
            if (it != scopes_[i].end()) return &it->second;
        }
        return nullptr;
    }
    static Value nothing(CType t, Machine& m) { return t == cF32 || t == cF64 ? Value::of(0.0) : t == cString || t == cChars ? m.str("") : Value::of(0); }
    void         blank(const Type& t, size_t d) {  // an empty array
        const int n = t.dims[d];
        if (n < 0) wrong("the length of the array is missing: name[10]");
        if (d + 1 < t.dims.size() || t.base == cServo) {
            for (int i = 0; i < n; ++i) d + 1 < t.dims.size() ? blank(t, d + 1) : native(nServo, 0);
            emit(oArray, n, n, t.base);
        } else {
            emit(oArray, n, 0, t.base);
        }
    }
    void filled(Type& t, size_t d) {  // { 1, 2, 3 }
        const int l = now().line;
        if (d + 1 == t.dims.size() && isCharacter(t.base) && (now().kind == Tok::Text || (at("{") && ahead().kind == Tok::Text))) {  // char name[20] = "abc"
            const bool        within = take("{");
            const std::string s      = t_[i_++].text;
            const int         n      = static_cast<int>(std::min<size_t>(s.size(), 100000)) + 1;
            if (within) need("}", "after the text");
            if (t.dims[d] < 0) t.dims[d] = n;
            if (n > t.dims[d]) throw Oops{l, "this text needs " + std::to_string(n) + " characters with the 0 at its end, and the char array has " + std::to_string(t.dims[d])};
            line_ = l;
            constant(m_.str(s)), constant(Value::of(t.dims[d])), native(tCells, 2);
            return;
        }
        need("{", "before the elements of the array");
        int  n = 0;
        Type inner;
        inner.base = t.base;
        inner.dims.assign(t.dims.begin() + static_cast<std::ptrdiff_t>(d) + 1, t.dims.end());
        while (!at("}")) {
            if (inner.array()) filled(t, d + 1);
            else value(*to(assignment(), inner));
            ++n;
            if (!take(",")) break;
        }
        need("}", "after the elements of the array, or a ',' between them");
        if (t.dims[d] < 0) t.dims[d] = std::max(1, n);
        if (n > t.dims[d]) throw Oops{l, "there are " + std::to_string(n) + " elements for an array of " + std::to_string(t.dims[d])};
        if (inner.array())
            for (; n < t.dims[d]; ++n) blank(t, d + 1);
        line_ = l;
        emit(oArray, t.dims[d], n, t.base);
    }
    void enumeration() {
        ++i_;
        const bool  own = takeWord("class");
        std::string n;
        if (now().kind == Tok::Name) n = name();
        const CType base = take(":") ? type().base : int_;
        enums_[n]        = base;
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
            scopes_.back()[n + "::" + k] = s;
            if (!own) scopes_.back()[k] = s;
            if (!take(",")) break;
        }
        need("}", "after the names of the 'enum'");
        need(";", "after the 'enum'");
    }
    void declaration(bool global) {
        const int l = now().line;
        line_       = l;
        if (word("enum")) return enumeration();
        if (!isType(now())) wrong(global ? "outside of functions there can only be declarations; this belongs into setup() or loop()" : "a type is missing");
        bool       still = false;
        const Type first = type(&still);
        do {
            Type              t = first;
            const std::string n = declarator(t);
            if (t.base == cVoid) throw Oops{l, "a variable cannot be void"};
            if (scopes_.back().count(n)) throw Oops{l, "'" + n + "' is declared twice"};
            const bool everywhere = global || still;
            Symbol     s;
            s.where = everywhere ? Symbol::Global : Symbol::Local;
            s.at    = everywhere ? m_.name(global ? n : "." + n + std::to_string(++hidden_)) : locals_++;
            // A static variable of a function gets its value only once.
            int once = -1, flag = 0;
            if (still && !global) {
                flag = m_.name("." + std::to_string(++hidden_));
                Code* code = code_;
                (void)code;
                emit(oIsSet, flag);
                once = emit(oIfTrue);
            }
            Ptr node = make(everywhere ? Is::Global : Is::Local, l, t);
            node->a = s.at;
            bool has = true;
            if (t.array()) {
                if (take("=") || at("{")) filled(t, 0);
                else blank(t, 0);
            } else if (t.base == cServo) {
                native(nServo, 0);
            } else if (at("=") || at("(") || at("{")) {
                const std::string close = at("(") ? ")" : at("{") ? "}" : "";
                ++i_;
                if (at("{")) wrong("only an array takes a list of values: " + n + "[] = {...}");
                Ptr e = assignment();
                if (!close.empty()) need(close.c_str(), "after the value");
                if (t.base == cArray || (t.base == cChars && e->type.chars())) t = e->type, t.fixed = first.fixed;  // auto; and char* p = name; is that array itself
                e = to(std::move(e), t);
                Value v;
                if (t.fixed && t.number() && constant(*e, v)) {  // known beforehand: no variable at all is needed
                    s.where = Symbol::Constant, s.value = v;
                    has = false;
                }
                if (has) value(*e);
            } else {
                if (t.base == cArray) throw Oops{l, "'auto' needs a value"};
                if (t.fixed) throw Oops{l, "a const needs its value at once"};
                if (everywhere || t.text()) constant(nothing(t.base, m_));
                else has = false;  // (what is in it nobody knows: using it is an error)
            }
            line_ = l;
            if (has) store(*node);
            else if (s.where == Symbol::Local) emit(oForget, s.at);
            if (once >= 0) {
                constant(Value::of(1)), emit(oSetGlobal, flag);
                land(once);
            }
            s.type            = t;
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
        if (isType(now()) && ahead().kind == Tok::Name) wrong(std::string("a variable cannot be declared in the condition of '") + of + "' here: declare it in the line before");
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
        const int list = locals_++, at_ = locals_++, var = locals_++, length = of->type.dims[0];
        Type      element = of->type;
        element.dims.erase(element.dims.begin());
        value(*of), emit(oSetLocal, list);
        constant(Value::of(0)), emit(oSetLocal, at_);
        const int again = next();
        emit(oLocal, at_), constant(Value::of(length)), emit(oOrder, 0, 0, kLess, int_);
        const int out = emit(oIfFalse);
        emit(oLocal, list), emit(oLocal, at_), emit(oElement);
        if (t.base == cArray || t.array() || element.array()) t = element;  // auto
        else if (t.base != element.base) {
            if (!t.number() || !element.number()) throw Oops{l, "the elements of this array have another type than '" + n + "'"};
            emit(oCast, element.base == cU64, 0, t.base);
        }
        emit(oSetLocal, var);
        Symbol s;
        s.where = Symbol::Local, s.at = var, s.type = t;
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
            return;
        }
        if (takeWord("while")) {
            const int again = next();
            Ptr       c     = bracketed("while");
            Value     v;
            const int out = constant(*c, v) && v.real() != 0.0 ? -1 : jumpUnless(*c);
            loops_.push_back({false, {}, {}, {}, -1});
            one();
            const Loop k = std::move(loops_.back());
            loops_.pop_back();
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
            value(*bracketed("while"));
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
                if (isType(now())) declaration(false);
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
                constant(Value::of(0));
            } else {
                Ptr e = expression();
                if (!gives) throw Oops{l, "'" + function_->name + "' is void: it gives back nothing"};
                value(*to(std::move(e), function_->gives));
            }
            emit(oReturn);
            need(";", "after 'return'");
            return;
        }
        if (word("else")) wrong("this 'else' has no 'if' (is there a ';' too many, or are { } missing?)");
        if (word("enum") || (isType(now()) && !(ahead().text == "(" && !enums_.count(now().text)) && ahead().text != "::")) return declaration(false);
        if (word("struct") || word("class") || word("goto") || word("try")) wrong("'" + now().text + "' is not supported here");
        Ptr e = expression();
        if (now().kind == Tok::Name && e->is == Is::Global) throw Oops{l, "two names stand side by side: '" + e->name + "' and '" + now().text + "'"};
        need(";", "at the end of the line");
        if (e->is == Is::Order && e->a == kEqual) throw Oops{l, "this only compares; to give a value, write a single ="};
        if (e->is == Is::Function) throw Oops{l, "brackets are missing after the name of the function: name();"};
        value(*e, false);
    }
    void body() {
        const size_t from = i_;
        type();
        take("*");
        const std::string n = name();
        i_                  = closing(i_) + 1;
        if (take(";")) return;  // only announced
        (void)from;
        Function& f  = *find(n);
        Code      c;
        c.name       = n;
        c.params     = static_cast<int>(f.takes.size());
        Code* outer  = code_;
        const int slots = locals_;
        code_ = &c, locals_ = 0, function_ = &f;
        scopes_.emplace_back();
        for (size_t i = 0; i < f.takes.size(); ++i) {
            Symbol s;
            s.where = Symbol::Local, s.type = f.takes[i], s.at = locals_++;
            if (!f.names[i].empty()) scopes_.back()[f.names[i]] = s;
        }
        block();
        scopes_.pop_back();
        line_ = i_ > 0 ? t_[i_ - 1].line : f.line;
        constant(nothing(f.gives.base, m_));
        emit(oReturn);
        c.locals = locals_;
        code_ = outer, locals_ = slots, function_ = nullptr;
        m_.program.code[static_cast<size_t>(f.code)] = std::move(c);
    }

    Machine&                                   m_;
    std::vector<Token>                         t_;
    std::set<std::string>                      includes_;
    std::map<std::string, CType>               enums_;
    size_t                                     i_ = 0;
    CType                                      int_, double_, char_;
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
        Reader             r;
        std::vector<Token> t = r.read(text);
        t.erase(std::remove_if(t.begin(), t.end(), [](const Token& k) { return k.kind == Tok::Name && (k.text == "IRAM_ATTR" || k.text == "ICACHE_RAM_ATTR" || k.text == "inline" || k.text == "register"); }), t.end());
        Translator(m, std::move(t), r.includes).program();
        return true;
    } catch (const Oops& o) {
        error = {o.line, o.text};
        return false;
    }
}

}  // namespace ckt
