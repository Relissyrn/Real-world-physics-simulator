// =============================================================================
//  circuit/patterns.cpp  -  regular expressions, and the sums of hashlib
// =============================================================================
//  What the libraries re and hashlib (books_more.cpp) need from below. A pattern
//  becomes a tree; matching tries one way after the other, and goes back when it
//  leads nowhere, as Python's own does. How many steps that takes is limited: some
//  patterns would need longer than anybody waits.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace ckt {

namespace {

enum Flag { kFold = 2, kLines = 8, kDotAll = 16, kSpaces = 64 };

constexpr long long kMostSteps = 4000000;
constexpr int       kMostDeep  = 900;  // (each takes some 700 bytes of the stack)

struct Wrong {  // in a pattern
    std::string what;
    size_t      at;
};

struct Node {
    enum Kind { Char, Any, In, Begin, End, First, Last, Word, NoWord, Group, Same, Look, Repeat } kind = Char;
    int  a = 0, b = 0;    // Char: its number; Group, Same: which one (Group 0: none); Repeat: least and most (-1: any number); Look: how wide it is, behind
    bool flag = false;    // Char, In: capital letters do not count; Any: a new line too; Begin, End: at each line; Look: it must not be there; Repeat: as few as possible
    bool back = false;    // Look: before this place
    bool no   = false;    // In: all but these
    std::vector<std::pair<int, int>> spans;
    std::string                      classes;  // d, D, w, W, s, S
    std::vector<std::vector<Node>>   ways;
};
using Row = std::vector<Node>;

struct Regex {
    std::vector<Row>                         ways;
    int                                      groups = 0, flags = 0;
    std::vector<std::pair<std::string, int>> names;
};

bool figure(int c) { return c >= '0' && c <= '9'; }
bool letter(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == 0xAA || c == 0xB5 || c == 0xBA || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00)); }
bool wordy(int c) { return figure(c) || letter(c) || c == '_'; }
bool blank(int c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x3000; }
int  lower(int c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F) ? c + 32 : c; }

std::vector<int> pointsOf(const std::string& s, bool bytes) {
    std::vector<int> all;
    all.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const int b = static_cast<unsigned char>(s[i]);
        int       n = bytes || b < 0xC0 ? 0 : b < 0xE0 ? 1 : b < 0xF0 ? 2 : 3, u = n == 0 ? b : n == 1 ? b & 31 : n == 2 ? b & 15 : b & 7;
        for (++i; n > 0 && i < s.size() && (s[i] & 0xC0) == 0x80; --n, ++i) u = u << 6 | (s[i] & 63);
        all.push_back(u);
    }
    return all;
}

class Reader {
public:
    Reader(const std::vector<int>& s, int flags) : s_(s) { r_.flags = flags; }
    Regex read() {
        r_.ways = ways(r_.flags);
        if (at_ < s_.size()) throw Wrong{"unbalanced parenthesis", at_};
        return std::move(r_);
    }

private:
    bool more() const { return at_ < s_.size(); }
    int  see(size_t k = 0) const { return at_ + k < s_.size() ? s_[at_ + k] : -1; }
    bool eat(int c) { return see() == c ? (++at_, true) : false; }

    std::vector<Row> ways(int flags) {
        std::vector<Row> all(1);
        while (more() && see() != ')') {
            if (eat('|')) all.emplace_back();
            else piece(all.back(), flags);
        }
        return all;
    }
    void piece(Row& to, int& flags) {
        const size_t begin = at_;
        const int    c     = s_[at_++];
        Node         n;
        if ((flags & kSpaces) && (blank(c) || c == '#')) {
            while (c == '#' && more() && s_[at_++] != '\n') {}
            return;
        }
        switch (c) {
            case '.': n.kind = Node::Any, n.flag = (flags & kDotAll) != 0; break;
            case '^': n.kind = Node::Begin, n.flag = (flags & kLines) != 0; break;
            case '$': n.kind = Node::End, n.flag = (flags & kLines) != 0; break;
            case '[': set(n, flags); break;
            case '(':
                if (!group(n, flags)) return;
                break;
            case '\\': escape(n, flags); break;
            case '*': case '+': case '?': throw Wrong{"nothing to repeat", begin};
            default: n.a = c, n.flag = (flags & kFold) != 0; break;
        }
        for (;;) {  // how often
            while ((flags & kSpaces) && blank(see())) ++at_;
            int          least = 0, most = -1;
            const size_t from  = at_;
            if (eat('*')) least = 0;
            else if (eat('+')) least = 1;
            else if (eat('?')) most = 1;
            else if (see() == '{' && counted(least, most)) {}
            else break;
            if (n.kind == Node::Repeat || n.kind == Node::Begin) throw Wrong{n.kind == Node::Repeat ? "multiple repeat" : "nothing to repeat", from};
            Node all;
            all.kind = Node::Repeat, all.a = least, all.b = most, all.flag = eat('?');
            all.ways.emplace_back();
            all.ways[0].push_back(std::move(n));
            n = std::move(all);
        }
        to.push_back(std::move(n));
    }
    bool counted(int& least, int& most) {  // {2}, {2,}, {,3}, {2,3}; anything else is just a bracket
        size_t     k    = at_ + 1;
        const auto read = [&](int& to) {
            const size_t from = k;
            long long    x    = 0;
            while (k < s_.size() && figure(s_[k])) x = std::min(x * 10 + (s_[k++] - '0'), 1000000ll);
            return k > from ? (to = static_cast<int>(x), true) : false;
        };
        int        a = 0, b = -1;
        const bool low = read(a);
        if (k < s_.size() && s_[k] == ',') {
            ++k;
            const bool high = read(b);
            if (!low && !high) return false;
        } else if (low) {
            b = a;
        } else {
            return false;
        }
        if (k >= s_.size() || s_[k] != '}') return false;
        if (b >= 0 && b < a) throw Wrong{"min repeat greater than max repeat", at_ + 1};
        return at_ = k + 1, least = a, most = b, true;
    }
    std::string name(int until) {
        std::string s;
        const size_t begin = at_;
        while (more() && see() != until) s += static_cast<char>(s_[at_++]);
        if (!more()) throw Wrong{"missing " + std::string(1, static_cast<char>(until)) + ", unterminated name", begin};
        if (s.empty()) throw Wrong{"missing group name", begin};
        return ++at_, s;
    }
    int named(const std::string& s, size_t begin) const {
        for (const auto& [n, k] : r_.names)
            if (n == s) return k;
        throw Wrong{"unknown group name '" + s + "'", begin};
    }
    bool group(Node& n, int& flags) {  // false: it was only a remark, or flags
        const size_t begin = at_ - 1;
        int          own   = flags;
        n.kind             = Node::Group;
        if (!eat('?')) {
            n.a = ++r_.groups;
        } else {
            const int c = more() ? s_[at_++] : -1;
            if (c == '#') {
                while (more() && see() != ')') ++at_;
                if (!eat(')')) throw Wrong{"missing ), unterminated comment", begin};
                return false;
            }
            if (c == 'P' && eat('<')) {
                const std::string s = name('>');
                for (const auto& p : r_.names)
                    if (p.first == s) throw Wrong{"redefinition of group name '" + s + "' as group " + std::to_string(r_.groups + 1) + "; was group " + std::to_string(p.second), begin + 4};
                n.a = ++r_.groups;
                r_.names.emplace_back(s, n.a);
            } else if (c == 'P' && eat('=')) {
                n.kind = Node::Same, n.a = named(name(')'), begin + 4), n.flag = (flags & kFold) != 0;
                return true;
            } else if (c == '=' || c == '!' || (c == '<' && (see() == '=' || see() == '!'))) {
                n.kind = Node::Look, n.back = c == '<';
                n.flag = (n.back ? s_[at_++] : c) == '!';
            } else if (c != ':') {  // (?i) for all of it, (?i:...) for this group
                bool off = false;
                for (int k = c;; k = more() ? s_[at_++] : -1) {
                    const int bit = k == 'i' ? kFold : k == 'm' ? kLines : k == 's' ? kDotAll : k == 'x' ? kSpaces : k == 'a' || k == 'u' || k == 'L' ? 0 : -1;
                    if (k == '-') off = true;
                    else if (k == ':') break;
                    else if (k == ')') return flags = own, r_.flags |= own, false;
                    else if (bit < 0) throw Wrong{"unknown extension ?" + std::string(1, static_cast<char>(k < 0 ? ' ' : k)), begin + 1};
                    else own = off ? own & ~bit : own | bit;
                }
            }
        }
        n.ways = ways(own);
        if (!eat(')')) throw Wrong{"missing ), unterminated subpattern", begin};
        if (n.kind == Node::Look && n.back)
            for (size_t k = 0; k < n.ways.size(); ++k) {
                const int w = widthOf(n.ways[k]);
                if (w < 0 || (k > 0 && w != n.a)) throw Wrong{"look-behind requires fixed-width pattern", std::string::npos};
                n.a = w;
            }
        return true;
    }
    static int widthOf(const Row& row) {  // -1: it depends
        int w = 0;
        for (const Node& n : row) {
            int k = n.kind <= Node::In ? 1 : 0;
            if (n.kind == Node::Same) return -1;
            if (n.kind == Node::Group) {
                k = widthOf(n.ways[0]);
                for (const Row& r : n.ways)
                    if (widthOf(r) != k) return -1;
            } else if (n.kind == Node::Repeat) {
                k = widthOf(n.ways[0]);
                if (n.a != n.b || k < 0) return -1;
                k *= n.a;
            }
            if (k < 0) return -1;
            w += k;
        }
        return w;
    }
    int number(int digits, int base) {
        int x = 0;
        for (int k = 0; k < digits; ++k, ++at_) {
            const int c = see(), d = figure(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
            if (d >= base) throw Wrong{"incomplete escape", at_};
            x = x * base + d;
        }
        return x;
    }
    // What a backslash and this letter stand for, both in and out of [...]; -1: a class, or something that only makes sense outside.
    int plain(int c, size_t begin) {
        switch (c) {
            case 'n': return '\n';
            case 't': return '\t';
            case 'r': return '\r';
            case 'f': return '\f';
            case 'v': return '\v';
            case 'a': return 7;
            case 'x': return number(2, 16);
            case 'u': return number(4, 16);
            case 'U': return number(8, 16);
            case 'd': case 'D': case 'w': case 'W': case 's': case 'S': return -1;
            default: break;
        }
        if (letter(c) && c < 128) throw Wrong{"bad escape \\" + std::string(1, static_cast<char>(c)), begin};
        return c;
    }
    void escape(Node& n, int flags) {
        const size_t begin = at_ - 1;
        if (!more()) throw Wrong{"bad escape (end of pattern)", begin};
        const int c = s_[at_++];
        n.flag = (flags & kFold) != 0;
        if (c == '0') return void(n.a = 0);
        if (figure(c)) {
            n.kind = Node::Same, n.a = c - '0';
            if (figure(see()) && n.a * 10 + see() - '0' <= r_.groups) n.a = n.a * 10 + s_[at_++] - '0';
            if (n.a > r_.groups) throw Wrong{"invalid group reference " + std::to_string(n.a), begin + 1};
            return;
        }
        switch (c) {
            case 'A': n.kind = Node::First; return;
            case 'Z': n.kind = Node::Last; return;
            case 'b': n.kind = Node::Word; return;
            case 'B': n.kind = Node::NoWord; return;
            default: break;
        }
        n.a = plain(c, begin);
        if (n.a < 0) n.kind = Node::In, n.classes = static_cast<char>(c);
    }
    void set(Node& n, int flags) {
        const size_t begin = at_ - 1;
        n.kind = Node::In, n.flag = (flags & kFold) != 0;
        n.no   = eat('^');
        const auto one = [&](int& x) {  // false: a class
            const size_t from = at_;
            x = s_[at_++];
            if (x != '\\') return true;
            if (!more()) throw Wrong{"unterminated character set", begin};
            const int c = s_[at_++];
            x = c == 'b' ? 8 : figure(c) ? (--at_, number(1, 8)) : plain(c, from);
            if (x < 0) n.classes += static_cast<char>(c);
            return x >= 0;
        };
        for (bool first = true;; first = false) {
            if (!more()) throw Wrong{"unterminated character set", begin};
            if (see() == ']' && !first) return void(++at_);
            int          lo = 0, hi = 0;
            const size_t from = at_;
            if (!one(lo)) continue;
            if (see() == '-' && see(1) != ']' && see(1) != -1) {
                ++at_;
                if (!one(hi) || hi < lo) throw Wrong{"bad character range", from};
            } else {
                hi = lo;
            }
            n.spans.emplace_back(lo, hi);
        }
    }

    const std::vector<int>& s_;
    size_t                  at_ = 0;
    Regex                   r_;
};

// Where it goes on when a part has matched. (Only for as long as the call that it is given to.)
class Next {
public:
    template <class F>
    Next(const F& f) : o_(&f), f_([](const void* o, int p) { return (*static_cast<const F*>(o))(p); }) {}
    bool operator()(int p) const { return f_(o_, p); }

private:
    const void* o_;
    bool (*f_)(const void*, int);
};

class Matcher {
public:
    Matcher(const Regex& r, const std::vector<int>& t, int end) : caps(static_cast<size_t>(2 * r.groups + 2), -1), r_(r), t_(t), end_(end) {}
    std::vector<int> caps;  // from and to, for all of it and for each group
    int              last  = 0;  // the group that has ended last
    long long        steps = 0;

    bool at(int p, bool whole, bool some) {  // 'whole': up to the end; 'some': not nothing
        std::fill(caps.begin(), caps.end(), -1);
        last = 0;
        const auto done = [&](int q) { return (whole && q != end_) || (some && q == p) ? false : (caps[1] = q, true); };
        caps[0] = p;
        return any(r_.ways, p, done);
    }

private:
    struct Deeper {
        int& n;
        explicit Deeper(int& k) : n(k) {
            if (++n > kMostDeep) throw Trouble{"RuntimeError", "this pattern goes too deep for the lab's own re: a group in it is repeated too often"};
        }
        ~Deeper() { --n; }
    };
    void tick() {
        if (++steps > kMostSteps) throw Trouble{"RuntimeError", "this pattern takes too long: it tries millions of ways"};
    }
    bool any(const std::vector<Row>& ways, int p, const Next& next) {
        return std::any_of(ways.begin(), ways.end(), [&](const Row& w) { return row(w, 0, p, next); });
    }
    bool row(const Row& v, size_t i, int p, const Next& next) {
        for (; i < v.size(); ++i) {
            const Node& n = v[i];
            tick();
            if (n.kind <= Node::In) {
                if (p >= end_ || !fits(n, t_[static_cast<size_t>(p)])) return false;
                ++p;
            } else if (n.kind <= Node::NoWord) {
                if (!holds(n, p)) return false;
            } else {
                return one(n, p, [&](int q) { return row(v, i + 1, q, next); });
            }
        }
        return next(p);
    }
    bool one(const Node& n, int p, const Next& next) {
        const Deeper deeper(deep_);
        if (n.kind == Node::Group) {
            const size_t a = static_cast<size_t>(2 * n.a);
            if (a == 0) return any(n.ways, p, next);
            return any(n.ways, p, [&](int q) {
                const int s = caps[a], e = caps[a + 1], l = last;
                caps[a] = p, caps[a + 1] = q, last = n.a;
                return next(q) || (caps[a] = s, caps[a + 1] = e, last = l, false);
            });
        }
        if (n.kind == Node::Same) {
            const int s = caps[static_cast<size_t>(2 * n.a)], e = caps[static_cast<size_t>(2 * n.a + 1)];
            if (s < 0 || p + (e - s) > end_) return false;
            for (int k = s; k < e; ++k) {
                const int x = t_[static_cast<size_t>(k)], y = t_[static_cast<size_t>(p + k - s)];
                if (x != y && !(n.flag && lower(x) == lower(y))) return false;
            }
            return next(p + (e - s));
        }
        if (n.kind == Node::Look) {
            const std::vector<int> was   = caps;
            const int              from  = n.back ? p - n.a : p;
            const bool             found = from >= 0 && any(n.ways, from, [&](int q) { return !n.back || q == p; });
            if (found == n.flag) return caps = was, false;
            if (n.flag) caps = was;
            return next(p) || (caps = was, false);
        }
        const Node& k = n.ways[0][0];
        if (k.kind > Node::In) return again(n, 0, p, next);
        const int most = n.b < 0 ? end_ - p : std::min(n.b, end_ - p);  // one character, so many times
        int       c    = 0;
        const auto more = [&] { return c < most && fits(k, t_[static_cast<size_t>(p + c)]) ? (tick(), ++c, true) : false; };
        while (c < n.a)
            if (!more()) return false;
        if (n.flag) {
            while (!next(p + c))
                if (!more()) return false;
            return true;
        }
        while (more()) {}
        for (; c >= n.a; --c)
            if (next(p + c)) return true;
        return false;
    }
    bool again(const Node& n, int c, int p, const Next& next) {
        const Deeper deeper(deep_);
        const auto   more = [&] {
            return (n.b < 0 || c < n.b) && row(n.ways[0], 0, p, [&](int q) { return q != p || c < n.a ? again(n, c + 1, q, next) : next(q); });
        };
        if (c < n.a) return more();
        return n.flag ? next(p) || more() : more() || next(p);
    }
    static bool fits(const Node& n, int c) {
        if (n.kind == Node::Char) return c == n.a || (n.flag && lower(c) == lower(n.a));
        if (n.kind == Node::Any) return n.flag || c != '\n';
        const auto in = [&n](int x) { return std::any_of(n.spans.begin(), n.spans.end(), [x](const std::pair<int, int>& s) { return x >= s.first && x <= s.second; }); };
        bool       is = in(c) || (n.flag && (in(lower(c)) || (lower(c) == c && lower(c - 32) == c && in(c - 32))));
        for (size_t k = 0; !is && k < n.classes.size(); ++k) {
            const char s = n.classes[k];
            is = s == 'd' ? figure(c) : s == 'D' ? !figure(c) : s == 'w' ? wordy(c) : s == 'W' ? !wordy(c) : s == 's' ? blank(c) : !blank(c);
        }
        return is != n.no;
    }
    bool holds(const Node& n, int p) const {
        const int size = static_cast<int>(t_.size());
        switch (n.kind) {
            case Node::Begin: return p == 0 || (n.flag && t_[static_cast<size_t>(p - 1)] == '\n');
            case Node::End: return p == end_ || (p == end_ - 1 && t_[static_cast<size_t>(p)] == '\n') || (n.flag && p < size && t_[static_cast<size_t>(p)] == '\n');
            case Node::First: return p == 0;
            case Node::Last: return p == end_;
            default: {
                const bool edge = (p > 0 && wordy(t_[static_cast<size_t>(p - 1)])) != (p < end_ && wordy(t_[static_cast<size_t>(p)]));
                return edge == (n.kind == Node::Word);
            }
        }
    }
    const Regex&            r_;
    const std::vector<int>& t_;
    const int               end_;
    int                     deep_ = 0;
};

struct Pattern : Gadget {
    Regex            r;
    Value            text;    // the last one that it was tried on ...
    std::vector<int> points;  // ... as numbers
    Pattern() : Gadget(Thing::Pattern, "Pattern") {}
    size_t bytes() const override { return points.capacity() * sizeof(int); }
    void   empties() override { Gadget::empties(), text = Value(); }
};
bool textIn(const Value& v, std::string& s, bool& bytes) {
    bytes = v.is(Sort::Bytes);
    if (v.is(Sort::Str)) return s = static_cast<Str*>(v.o)->s, true;
    return bytes && (s = static_cast<Bytes*>(v.o)->text(), true);
}
Did pCompile(Call& c) {  // text, flags: the pattern, how many groups it has, their names, its flags
    std::string s;
    bool        bytes = false;
    if (c.n < 2 || !textIn(c.pos[0], s, bytes)) return c.raise("TypeError", "first argument must be string or compiled pattern");
    Pattern* const p    = c.m.make<Pattern>();
    const Value    held = Value::of(static_cast<Object*>(p));
    try {
        p->r = Reader(pointsOf(s, bytes), static_cast<int>(c.pos[1].i)).read();
    } catch (const Wrong& w) {
        return c.raise("ValueError", w.what + (w.at == std::string::npos ? "" : " at position " + std::to_string(w.at)));
    }
    Dict* const names = c.m.make<Dict>();
    const Value all   = Value::of(static_cast<Object*>(names));
    for (const auto& [n, k] : p->r.names) c.m.store(*names, c.m.str(n), Value::of(k));
    c.m.toil(200 * s.size());
    return c.give(c.m.list({held, Value::of(p->r.groups), all, Value::of(p->r.flags)}, Sort::Tuple));
}
Did pFind(Call& c) {  // (pattern, text, from, to, how): from and to of all and of each group, and the group that has ended last. how: 0 anywhere from there on, 1 just there, 2 all of it; + 4: not nothing at that place
    std::string s;
    bool        bytes = false;
    if (c.n < 5 || !c.pos[0].is(Sort::Gadget) || static_cast<Gadget*>(c.pos[0].o)->thing != Thing::Pattern) return c.raise("TypeError", "a pattern is needed");
    Pattern& p = *static_cast<Pattern*>(c.pos[0].o);
    if (!c.pos[1].is(Sort::Str) && !c.pos[1].is(Sort::Bytes)) return c.raise("TypeError", "expected string or bytes-like object, got '" + std::string(c.m.typeName(c.pos[1])) + "'");
    if (c.pos[1].is(Sort::Bytes) || p.text.t != Value::tObject || p.text.o != c.pos[1].o) {
        textIn(c.pos[1], s, bytes);
        p.points = pointsOf(s, bytes), p.text = c.pos[1];
        c.m.toil(s.size());
    }
    const long long size = static_cast<long long>(p.points.size()), end = std::clamp(c.pos[3].isNone() ? size : c.pos[3].i, 0ll, size), from = std::max(0ll, c.pos[2].i), how = c.pos[4].i;
    if (from > end) return c.nothing();
    Matcher m(p.r, p.points, static_cast<int>(end));
    bool    found = false;
    for (long long at = from; at <= end && !found; ++at) {
        found = m.at(static_cast<int>(at), (how & 3) == 2, (how & 4) != 0 && at == from);
        if ((how & 3) != 0) break;
    }
    c.m.toil(static_cast<size_t>(16 * m.steps));
    if (!found) return c.nothing();
    std::vector<Value> all;
    for (int k : m.caps) all.push_back(Value::of(k));
    all.push_back(Value::of(m.last));
    return c.give(c.m.list(std::move(all), Sort::Tuple));
}

// ---- Sums over rows of bytes ---------------------------------------------------------------------------------------------------------------
using U32 = std::uint32_t;
using U64 = std::uint64_t;
U32 left(U32 x, int n) { return x << n | x >> (32 - n); }
U32 right(U32 x, int n) { return x >> n | x << (32 - n); }
U64 right(U64 x, int n) { return x >> n | x << (64 - n); }

// The text, a 1, noughts, and how many bits it had (in an eighth of a block): a whole number of blocks.
// ('before': so many bytes of it have already been worked in.)
std::string padded(std::string s, size_t block, bool big, U64 before) {
    const U64 bits = (before + static_cast<U64>(s.size())) * 8;
    s += '\x80';
    while (s.size() % block != block - block / 8) s += '\0';
    s.append(block / 8 - 8, '\0');
    for (int k = 0; k < 8; ++k) s += static_cast<char>(bits >> (8 * (big ? 7 - k : k)) & 255);
    return s;
}
template <class T>
T wordAt(const std::string& s, size_t at, bool big) {
    T x = 0;
    for (size_t k = 0; k < sizeof(T); ++k) x = static_cast<T>(x << 8 | static_cast<unsigned char>(s[at + (big ? k : sizeof(T) - 1 - k)]));
    return x;
}
template <class T>
std::string written(const T* h, size_t words, bool big) {
    std::string s;
    for (size_t i = 0; i < words; ++i)
        for (size_t k = 0; k < sizeof(T); ++k) s += static_cast<char>(h[i] >> (8 * (big ? sizeof(T) - 1 - k : k)) & 255);
    return s;
}
const std::array<int, 80>& primes() {
    static const std::array<int, 80> all = [] {
        std::array<int, 80> p{};
        int                 n = 0;
        for (int k = 2; n < 80; ++k) {
            bool is = true;
            for (int d = 2; d * d <= k; ++d) is = is && k % d != 0;
            if (is) p[static_cast<size_t>(n++)] = k;
        }
        return p;
    }();
    return all;
}
// The first 64 bits behind the point of a prime's square root or cube root, which is where SHA-2's numbers come from.
U64 behind(int prime, int root) {
    const auto above = [&](U64 whole, U64 part) {  // (whole + part / 2^64)^root > prime? In pieces of 32 bits
        const std::array<U64, 3> x = {part & 0xFFFFFFFFu, part >> 32, whole};
        std::array<U64, 12>      y{};
        y[0] = 1;
        size_t n = 1;
        for (int k = 0; k < root; ++k) {
            std::array<U64, 12> z{};
            for (size_t i = 0; i < n; ++i) {
                U64 carry = 0;
                for (size_t j = 0; j < 3; ++j) {
                    const U64 t = z[i + j] + y[i] * x[j] + carry;
                    z[i + j] = t & 0xFFFFFFFFu, carry = t >> 32;
                }
                z[i + 3] += carry;
            }
            y = z, n += 3;
        }
        return y[static_cast<size_t>(2 * root)] + (y[static_cast<size_t>(2 * root) + 1] << 32) >= static_cast<U64>(prime);
    };
    U64 whole = 0, part = 0;
    while (!above(whole + 1, 0)) ++whole;
    for (int bit = 63; bit >= 0; --bit)
        if (const U64 more = part | U64{1} << bit; !above(whole, more)) part = more;
    return part;
}
// What the hash functions do with the block that begins at 'at': it goes into their state h.
template <class T>
void sha2(std::array<T, 8>& h, const std::string& s, size_t at) {
    constexpr bool   wide   = sizeof(T) == 8;
    constexpr size_t rounds = wide ? 80 : 64;
    static const std::array<T, 80> k = [] {
        std::array<T, 80> all{};
        for (size_t i = 0; i < rounds; ++i) all[i] = static_cast<T>(behind(primes()[i], 3) >> (64 - 8 * sizeof(T)));
        return all;
    }();
    static constexpr int r[2][12] = {{7, 18, 3, 17, 19, 10, 6, 11, 25, 2, 13, 22}, {1, 8, 7, 19, 61, 6, 14, 18, 41, 28, 34, 39}};
    const int* const     q        = r[wide ? 1 : 0];
    std::array<T, 80>    w{};
    for (size_t i = 0; i < 16; ++i) w[i] = wordAt<T>(s, at + i * sizeof(T), true);
    for (size_t i = 16; i < rounds; ++i)
        w[i] = static_cast<T>(w[i - 16] + (right(w[i - 15], q[0]) ^ right(w[i - 15], q[1]) ^ w[i - 15] >> q[2]) + w[i - 7] + (right(w[i - 2], q[3]) ^ right(w[i - 2], q[4]) ^ w[i - 2] >> q[5]));
    std::array<T, 8> v = h;
    for (size_t i = 0; i < rounds; ++i) {
        const T a = static_cast<T>(v[7] + (right(v[4], q[6]) ^ right(v[4], q[7]) ^ right(v[4], q[8])) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i]);
        const T b = static_cast<T>((right(v[0], q[9]) ^ right(v[0], q[10]) ^ right(v[0], q[11])) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2])));
        v = {static_cast<T>(a + b), v[0], v[1], v[2], static_cast<T>(v[3] + a), v[4], v[5], v[6]};
    }
    for (size_t i = 0; i < 8; ++i) h[i] = static_cast<T>(h[i] + v[i]);
}
std::array<U64, 8> firstOf(size_t from) {
    std::array<U64, 8> h{};
    for (size_t i = 0; i < 8; ++i) h[i] = behind(primes()[from + i], 2);
    return h;
}
void sha1(std::array<U32, 5>& h, const std::string& s, size_t at) {
    std::array<U32, 80> w{};
    for (size_t i = 0; i < 80; ++i) w[i] = i < 16 ? wordAt<U32>(s, at + 4 * i, true) : left(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    std::array<U32, 5> v = h;
    for (size_t i = 0; i < 80; ++i) {
        const U32 f = i < 20 ? (v[1] & v[2]) | (~v[1] & v[3]) : i < 40 || i >= 60 ? v[1] ^ v[2] ^ v[3] : (v[1] & v[2]) | (v[1] & v[3]) | (v[2] & v[3]);
        const U32 k = i < 20 ? 0x5A827999u : i < 40 ? 0x6ED9EBA1u : i < 60 ? 0x8F1BBCDCu : 0xCA62C1D6u;
        v = {left(v[0], 5) + f + v[4] + k + w[i], v[0], left(v[1], 30), v[2], v[3]};
    }
    for (size_t i = 0; i < 5; ++i) h[i] += v[i];
}
void md5(std::array<U32, 4>& h, const std::string& s, size_t at) {
    static constexpr int              kTurn[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    static const std::array<U32, 64> k           = [] {
        std::array<U32, 64> all{};
        for (size_t i = 0; i < 64; ++i) all[i] = static_cast<U32>(std::floor(std::fabs(std::sin(static_cast<double>(i) + 1.0)) * 4294967296.0));
        return all;
    }();
    static constexpr size_t kFirst[4] = {0, 1, 5, 0}, kNext[4] = {1, 5, 3, 7};  // (which word is next)
    U32 a = h[0], b = h[1], c = h[2], d = h[3];
    for (size_t part = 0; part < 4; ++part)
        for (size_t i = 0; i < 16; ++i) {  // (in plain steps: Visual Studio's optimizer has made something wrong of a shorter form)
            const U32 f = part == 0 ? d ^ (b & (c ^ d)) : part == 1 ? c ^ (d & (b ^ c)) : part == 2 ? b ^ c ^ d : c ^ (b | ~d);
            const U32 x = a + f + k[16 * part + i] + wordAt<U32>(s, at + 4 * ((kFirst[part] + kNext[part] * i) % 16), false);
            a = d, d = c, c = b, b += left(x, kTurn[part][i % 4]);
        }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d;
}
// The state (written as bytes; none: the one that it begins with) after the whole blocks of s.
template <class T, size_t N, class Stir>
std::string stirred(const std::string& state, std::array<T, N> h, const std::string& s, bool big, Stir stir) {
    if (!state.empty())
        for (size_t i = 0; i < N; ++i) h[i] = wordAt<T>(state, i * sizeof(T), big);
    for (size_t at = 0; at + 16 * sizeof(T) <= s.size(); at += 16 * sizeof(T)) stir(h, s, at);
    return written(h.data(), N, big);
}
std::string stirred(const std::string& what, const std::string& state, const std::string& s) {
    static const std::array<U64, 8> first = firstOf(0), second = firstOf(8);  // (SHA-256 and SHA-224 begin with halves of these)
    if (what == "md5") return stirred(state, std::array<U32, 4>{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u}, s, false, md5);
    if (what == "sha1") return stirred(state, std::array<U32, 5>{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u}, s, true, sha1);
    if (what == "sha512" || what == "sha384") return stirred(state, what == "sha512" ? first : second, s, true, sha2<U64>);
    std::array<U32, 8> h{};
    for (size_t i = 0; i < 8; ++i) h[i] = static_cast<U32>(what == "sha256" ? first[i] >> 32 : second[i]);
    return stirred(state, h, s, true, sha2<U32>);
}
Did digested(Call& c, bool ends) {  // which one, bytes[, the state before them, how many bytes went into it]
    static constexpr struct {
        const char* name;
        size_t      size, state, block;
    } kAll[] = {{"md5", 16, 16, 64}, {"sha1", 20, 20, 64}, {"sha224", 28, 32, 64}, {"sha256", 32, 32, 64}, {"sha384", 48, 64, 128}, {"sha512", 64, 64, 128}};
    std::string s, state;
    bool        bytes = false, both = true;
    if (c.n < 2 || !c.pos[0].is(Sort::Str) || !textIn(c.pos[1], s, bytes) || !bytes || (c.n > 2 && (!textIn(c.pos[2], state, both) || !both)))
        return c.raise("TypeError", "object supporting the buffer API required");
    const std::string& what   = static_cast<Str*>(c.pos[0].o)->s;
    const long long    before = c.whole(3, nullptr, 0);
    for (const auto& k : kAll) {
        if (what != k.name) continue;
        if ((!state.empty() && state.size() != k.state) || before < 0 || before % static_cast<long long>(k.block) != 0) return c.raise("ValueError", "this is no state of " + what);
        c.m.toil(40 * (s.size() + (ends ? 64 : 0)));
        if (!ends) return c.give(c.m.data(stirred(what, state, s)));
        return c.give(c.m.data(stirred(what, state, padded(std::move(s), k.block, what != "md5", static_cast<U64>(before))).substr(0, k.size)));
    }
    return c.raise("ValueError", "unsupported hash type " + what);
}
Did pDigest(Call& c) { return digested(c, true); }
Did pStir(Call& c) { return digested(c, false); }  // (whole blocks: the state after them)

const std::vector<Entry> kPatterns = {{"compile", pCompile, 0, 0}, {"find", pFind, 0, 0}, {"digest", pDigest, 0, 0}, {"stir", pStir, 0, 0}};

}  // namespace

const std::vector<Entry>& patternEntries() { return kPatterns; }

}  // namespace ckt
