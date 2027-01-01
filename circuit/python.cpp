// =============================================================================
//  circuit/python.cpp  -  translates Python into the machine's instructions
// =============================================================================
//  The text becomes words, the words a tree of statements and expressions, and the
//  tree instructions. In between, every function finds out which of its names are
//  its own, which belong to a function around it, and which to the whole program.
// =============================================================================
#include "arrays.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <utility>

namespace ckt {
namespace {

struct Oops {  // a mistake in the program
    int         line;
    std::string text;
};

// ---- Words ----------------------------------------------------------------------------------------------------------------
enum class Tok { End, Line, Indent, Dedent, Name, Whole, Broken, Text, Sign };
struct Token {
    Tok         kind;
    int         line;
    std::string text;
    bool        raw = false, format = false, bytes = false;  // of a text: r"...", f"...", b"..."
    bool        turned = false;                              // of a number: 2j
};

bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c & 0x80); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isKeyword(const std::string& s) {
    static const std::set<std::string> kWords = {"False", "None", "True", "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif", "else", "except",
                                                 "finally", "for", "from", "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try",
                                                 "while", "with", "yield"};
    return kWords.count(s) > 0;
}

std::vector<Token> words(const std::string& s, int line, bool expression) {
    std::vector<Token>               out;
    std::vector<int>                 indents{0}, letters{0};  // letters: how many characters those are
    std::vector<std::pair<char, int>> brackets;
    size_t                           i     = 0;
    bool                             fresh = !expression;  // at the beginning of a line
    auto at = [&s](size_t k) { return k < s.size() ? s[k] : '\0'; };
    while (true) {
        if (fresh && brackets.empty()) {
            int    width = 0;
            size_t k     = i;
            for (;; ++k) {
                if (at(k) == ' ') ++width;
                else if (at(k) == '\t') width = (width / 8 + 1) * 8;
                else if (at(k) != '\r') break;
            }
            if (k < s.size() && (s[k] == '\n' || s[k] == '#')) {  // nothing on this line
                while (k < s.size() && s[k] != '\n') ++k;
                i = k;
                if (i < s.size()) ++i, ++line;
                continue;
            }
            if (k < s.size()) {
                const int  n = static_cast<int>(k - i);
                const auto mixed = [&] {
                    if ((width < indents.back()) != (n < letters.back()) || (width > indents.back()) != (n > letters.back()))
                        throw Oops{line, "TabError: tabs and spaces are mixed in the indentation: use only spaces"};
                };
                mixed();
                if (width > indents.back()) indents.push_back(width), letters.push_back(n), out.push_back({Tok::Indent, line, ""});
                while (width < indents.back()) {
                    indents.pop_back(), letters.pop_back(), out.push_back({Tok::Dedent, line, ""});
                    mixed();
                    if (width > indents.back()) throw Oops{line, "this line begins further left than its block, but not where a block before it does"};
                }
            }
            i = k, fresh = false;
        }
        while (at(i) == ' ' || at(i) == '\t' || at(i) == '\r') ++i;
        if (i >= s.size()) break;
        const char c = s[i];
        if (c == '#') {
            while (i < s.size() && s[i] != '\n') ++i;
            continue;
        }
        if (c == '\\' && (at(i + 1) == '\n' || (at(i + 1) == '\r' && at(i + 2) == '\n'))) {
            i += at(i + 1) == '\n' ? 2 : 3, ++line;
            continue;
        }
        if (c == '\n') {
            ++i;
            if (brackets.empty() && !expression) out.push_back({Tok::Line, line, ""}), fresh = true;
            ++line;
            continue;
        }
        // A text, perhaps with letters before its quote.
        size_t q = i;
        while (q < i + 2 && std::strchr("rRbBuUfF", at(q)) && at(q)) ++q;
        if (at(q) == '"' || at(q) == '\'') {
            Token t{Tok::Text, line, ""};
            for (size_t k = i; k < q; ++k) {
                if (s[k] == 'r' || s[k] == 'R') t.raw = true;
                if (s[k] == 'f' || s[k] == 'F') t.format = true;
                if (s[k] == 'b' || s[k] == 'B') t.bytes = true;
            }
            const char quote = s[q];
            const bool three = at(q + 1) == quote && at(q + 2) == quote;
            const int  from  = line;
            for (i = q + (three ? 3 : 1);; ++i) {
                if (i >= s.size() || (s[i] == '\n' && !three)) throw Oops{from, "this text has no closing quote"};
                if (s[i] == quote && (!three || (at(i + 1) == quote && at(i + 2) == quote))) break;
                if (s[i] == '\\' && i + 1 < s.size()) t.text += s[i++];
                if (s[i] == '\n') ++line;
                if (s[i] != '\r') t.text += s[i];
            }
            i += three ? 3 : 1;
            out.push_back(t);
            continue;
        }
        if (isDigit(c) || (c == '.' && isDigit(at(i + 1)))) {
            Token t{Tok::Whole, line, ""};
            if (c == '0' && std::strchr("xXbBoO", at(i + 1)) && at(i + 1)) {
                t.text = s.substr(i, 2), i += 2;
                while (isDigit(at(i)) || isLetter(at(i))) t.text += s[i] == '_' ? "" : std::string(1, s[i]), ++i;
            } else {
                bool dot = false;  // (2.5.is_integer(): the second one is not of the number)
                while (isDigit(at(i)) || (at(i) == '.' && !dot) || at(i) == '_' || at(i) == 'e' || at(i) == 'E' || ((at(i) == '+' || at(i) == '-') && (at(i - 1) == 'e' || at(i - 1) == 'E'))) {
                    if (s[i] == '.' || s[i] == 'e' || s[i] == 'E') t.kind = Tok::Broken, dot = true;
                    if (s[i] != '_') t.text += s[i];
                    ++i;
                }
                if ((at(i) | 32) == 'j' && !isLetter(at(i + 1)) && !isDigit(at(i + 1))) t.kind = Tok::Broken, t.turned = true, ++i;
                if (isLetter(at(i))) throw Oops{line, "this is neither a number nor a name: " + t.text + s[i]};
            }
            out.push_back(t);
            continue;
        }
        if (isLetter(c)) {
            if (s.compare(i, 2, "\xE2\x80") == 0) throw Oops{line, "use the plain quotes ' or \" (these ones were made for books)"};
            Token t{Tok::Name, line, ""};
            while (isLetter(at(i)) || isDigit(at(i))) t.text += s[i++];
            out.push_back(t);
            continue;
        }
        static const char* const kSigns[] = {"**=", "//=", ">>=", "<<=", "...", "@=", "->", ":=", "==", "!=", "<=", ">=", "**", "//", "<<", ">>", "+=", "-=", "*=", "/=", "%=",
                                             "&=", "|=", "^=", "+", "-", "*", "/", "%", "&", "|", "^", "~", "<", ">", "(", ")", "[", "]", "{", "}", ",", ":", ".", ";", "=", "@"};
        const char* found = nullptr;
        for (const char* k : kSigns)
            if (!found && s.compare(i, std::strlen(k), k) == 0) found = k;
        if (!found) throw Oops{line, std::string("this sign has no meaning here: ") + c};
        if (std::strchr("([{", c)) brackets.push_back({c, line});
        if (std::strchr(")]}", c)) {
            const char opens = c == ')' ? '(' : c == ']' ? '[' : '{';
            if (brackets.empty()) throw Oops{line, std::string("there is a '") + c + "' without its '" + opens + "'"};
            if (brackets.back().first != opens) throw Oops{line, std::string("this '") + c + "' does not fit the '" + brackets.back().first + "' of line " + std::to_string(brackets.back().second)};
            brackets.pop_back();
        }
        out.push_back({Tok::Sign, line, found});
        i += std::strlen(found);
    }
    if (!brackets.empty()) throw Oops{brackets.back().second, std::string("this '") + brackets.back().first + "' is never closed"};
    if (!expression) {
        if (!out.empty() && out.back().kind != Tok::Line) out.push_back({Tok::Line, line, ""});
        for (; indents.size() > 1; indents.pop_back()) out.push_back({Tok::Dedent, line, ""});
    }
    out.push_back({Tok::End, line, ""});
    return out;
}

std::string unescape(const std::string& s, bool bytes = false) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out += s[i];
            continue;
        }
        const char c = s[++i];
        const int  hex = c == 'x' ? 2 : bytes ? 0 : c == 'u' ? 4 : c == 'U' ? 8 : 0;
        if (hex) {
            const unsigned long u = std::strtoul(s.substr(i + 1, static_cast<size_t>(hex)).c_str(), nullptr, 16);
            out += bytes ? std::string(1, static_cast<char>(u)) : utf8(u);
            i += static_cast<size_t>(hex);
        } else if (c >= '0' && c <= '7') {  // \033: a number with eight figures
            unsigned long u = static_cast<unsigned long>(c - '0');
            for (int k = 0; k < 2 && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7'; ++k) u = u * 8 + static_cast<unsigned long>(s[++i] - '0');
            out += bytes ? std::string(1, static_cast<char>(u)) : utf8(u);
        } else if (c == 'n') out += '\n';
        else if (c == 't') out += '\t';
        else if (c == 'r') out += '\r';
        else if (c == 'a') out += '\a';
        else if (c == 'b') out += '\b';
        else if (c == 'f') out += '\f';
        else if (c == 'v') out += '\v';
        else if (c == '\\' || c == '\'' || c == '"') out += c;
        else if (c != '\n') out += '\\', out += c;
    }
    return out;
}

// ---- The tree -----------------------------------------------------------------------------------------------------------------
enum class Is {
    Const, Name, Attr, Item, Slice, Call, Binary, Compare, And, Or, Not, Minus, Plus, Invert, IfElse, List, Tuple, Dict, ListOf, DictOf, Clause, Lambda, Joined, Shown, Walrus, Spread, Set, Cut,
    Block, Expr, Assign, Change, If, While, For, Def, Class, Return, Break, Continue, Pass, Import, From, Global, Nonlocal, Try, Except, Raise, Del, Assert, With,
    Yield, Await
};
enum { kIn = 100, kNotIn, kIs, kIsNot };

struct Scope;
struct Node;
using Ptr = std::unique_ptr<Node>;
struct Node {
    Is                       is;
    int                      line;
    std::string              text;
    int                      op = 0;
    Value                    value;
    std::vector<Ptr>         kids;   // some may be missing
    std::vector<std::string> names;
    std::vector<int>         ops;
    bool                     rest = false;       // of a function: *args
    bool                     more = false;       // of a function: **more
    int                      only = 0;           // of a function: so many parameters can only be given by name
    Scope*                   scope = nullptr;    // of a function
    int                      height = 1;         // of an expression: how far its end is below it
    std::vector<Ptr>         around;             // of a function or a class: its decorators, the outermost first
    bool                     async = false;      // async def, async for, async with
    std::vector<std::pair<std::string, std::string>> hints{};  // of a function or a class: what the names in it are said to be
};
// (A row such as a + b + c ... grows with every link, though nothing in it is nested.)
Ptr measured(Ptr n) {
    for (const Ptr& k : n->kids)
        if (k) n->height = std::max(n->height, k->height + 1);
    if (n->height > 300) throw Oops{n->line, "this expression is too long: divide it into several lines"};
    return n;
}
Ptr node(Is is, int line, Ptr a = nullptr, Ptr b = nullptr, Ptr c = nullptr) {
    Ptr n(new Node{is, line, "", 0, Value(), {}, {}, {}, false, false, 0, nullptr, 1, {}, false});
    if (a || b || c) n->kids.push_back(std::move(a));
    if (b || c) n->kids.push_back(std::move(b));
    if (c) n->kids.push_back(std::move(c));
    return measured(std::move(n));
}

// Gives a name of a comprehension's own a name that nothing else has.
void rename(Node* n, const std::string& from, const std::string& to) {
    if (!n) return;
    const bool own = n->is == Is::Lambda && std::find(n->names.begin(), n->names.end(), from) != n->names.end();
    if ((n->is == Is::Name || n->is == Is::Walrus) && n->text == from) n->text = to;
    for (Ptr& k : n->kids)
        if (!own || &k != &n->kids.back()) rename(k.get(), from, to);  // (lambda i=i: i has an i of its own)
    for (Ptr& k : n->around) rename(k.get(), from, to);
}
void targetNames(const Node* n, std::vector<std::string>& names) {
    if (!n) return;
    if (n->is == Is::Name) names.push_back(n->text);
    if (n->is == Is::Tuple || n->is == Is::List || n->is == Is::Spread)
        for (const Ptr& k : n->kids) targetNames(k.get(), names);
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

class Parser {
public:
    Parser(std::vector<Token> t, Machine& m, int& hidden) : t_(std::move(t)), m_(m), hidden_(hidden) {}

    Ptr program() {
        Ptr all = node(Is::Block, 1);
        while (now().kind != Tok::End) statement(*all);
        return all;
    }
    Ptr alone() {  // the expression in a f"{...}"
        Ptr e = expressions();
        if (now().kind != Tok::End) throw Oops{now().line, "this cannot be read as an expression: " + now().text};
        return e;
    }

private:
    const Token& now() const { return t_[i_]; }
    const Token& ahead() const { return t_[std::min(i_ + 1, t_.size() - 1)]; }
    bool         at(const char* s) const { return (now().kind == Tok::Sign || now().kind == Tok::Name) && now().text == s; }
    bool         take(const char* s) { return at(s) ? ++i_, true : false; }
    [[noreturn]] void wrong(const std::string& why) const { throw Oops{now().line, why}; }
    std::string  here() const {
        switch (now().kind) {
            case Tok::End: return "the end of the program";
            case Tok::Line: return "the end of the line";
            case Tok::Indent: case Tok::Dedent: return "another indentation";
            case Tok::Text: return "a text";
            default: return "'" + now().text + "'";
        }
    }
    void need(const char* s, const char* after) {
        if (!take(s)) wrong(std::string("a '") + s + "' is missing " + after + "; there is " + here() + " instead");
    }
    std::string name() {
        if (now().kind != Tok::Name) wrong("a name is missing; there is " + here() + " instead");
        if (isKeyword(now().text)) wrong("'" + now().text + "' is a word of Python's own and cannot be a name");
        return t_[i_++].text;
    }
    void endLine() {
        if (now().kind == Tok::Line) {
            ++i_;
            return;
        }
        if (now().kind == Tok::End || now().kind == Tok::Dedent) return;
        if (at("=")) wrong("only one thing can be compared with ==, and given a value with =");
        wrong("the line should end here, but there is " + here());
    }

    // ---- Statements
    Ptr block(const char* after) {
        if (at("=")) wrong("to compare, write == (a single = gives a name a value)");
        need(":", after);
        Ptr b = node(Is::Block, now().line);
        if (now().kind != Tok::Line) {  // if x: y = 1
            line(*b);
            return b;
        }
        ++i_;
        if (now().kind != Tok::Indent) wrong("the lines that belong to the one before it must be indented");
        ++i_;
        while (now().kind != Tok::Dedent && now().kind != Tok::End) statement(*b);
        if (now().kind == Tok::Dedent) ++i_;
        return b;
    }
    void statement(Node& to) {
        const int   l = now().line;
        const Level deeper(blocks_, kMostBlocks, l);
        if (now().kind == Tok::Indent) wrong("this line is indented, but the line before it does not begin a block");
        if (at("@")) {
            std::vector<Ptr> around;
            while (take("@")) around.push_back(expression()), endLine();
            if (!at("def") && !at("class") && !at("async")) throw Oops{l, "after an @ there must be a function or a class"};
            statement(to);
            to.kids.back()->around = std::move(around);
            return;
        }
        if (take("async")) {
            if (!at("def") && !at("for") && !at("with")) wrong("after 'async' there must be 'def', 'for' or 'with'");
            const bool with = at("with");
            statement(to);
            Node* n = to.kids.back().get();
            for (n->async = true; with && n->kids[2]->kids.size() == 1 && n->kids[2]->kids[0]->is == Is::With && n->kids[2]->kids[0]->op; n->async = true) n = n->kids[2]->kids[0].get();
            return;
        }
        if (at("if") || at("while")) {
            const bool loop = at("while");
            ++i_;
            Ptr c = expression();
            Ptr n = node(loop ? Is::While : Is::If, l, std::move(c), block(loop ? "after the condition of 'while'" : "after the condition of 'if'"));
            n->kids.push_back(otherwise(!loop));
            to.kids.push_back(std::move(n));
            return;
        }
        if (take("for")) {
            Ptr target = targets();
            need("in", "after the name in 'for'");
            Ptr n = node(Is::For, l, std::move(target), expressions());
            n->kids.push_back(block("at the end of the 'for' line"));
            n->kids.push_back(otherwise(false));
            to.kids.push_back(std::move(n));
            return;
        }
        if (take("def")) return to.kids.push_back(function(l));
        if (take("class")) {
            Ptr n   = node(Is::Class, l);
            n->text = name();
            Ptr base = node(Is::Tuple, l);
            if (take("(")) {
                while (!at(")")) {
                    Ptr one = expression();
                    if (take("=")) {  // (metaclass=ABCMeta: as if it came from ABC)
                        if (one->is != Is::Name || one->text != "metaclass") wrong("only metaclass=... can stand here besides the classes that this one is made from");
                        Ptr meta = expression();
                        if (meta->text != "ABCMeta" && meta->text != "type") wrong("a metaclass of its own is not supported here");
                        if (meta->text == "ABCMeta") base->kids.push_back(std::move(meta));
                    } else if (one->is != Is::Name || one->text != "object") base->kids.push_back(std::move(one));  // (every class is an object)
                    if (!take(",")) break;
                }
                need(")", "after the class that this one is made from");
            }
            n->kids.push_back(std::move(base));
            auto* const outer = std::exchange(notes_, &n->hints);
            n->kids.push_back(block("after the name of the class"));
            notes_ = outer;
            return to.kids.push_back(std::move(n));
        }
        if (take("try")) {
            Ptr n = node(Is::Try, l);
            n->kids.push_back(block("after 'try'"));
            n->kids.push_back(nullptr), n->kids.push_back(nullptr);  // else, finally
            while (at("except")) {
                Ptr e = node(Is::Except, now().line);
                ++i_;
                Ptr what;
                if (!at(":")) what = expression();
                if (at(",")) wrong("several exceptions stand in brackets: except (A, B):");
                if (take("as")) e->text = name();
                e->kids.push_back(std::move(what));
                e->kids.push_back(block("at the end of the 'except' line"));
                n->kids.push_back(std::move(e));
            }
            if (take("else")) n->kids[1] = block("after 'else'");
            if (take("finally")) n->kids[2] = block("after 'finally'");
            if (n->kids.size() == 3 && !n->kids[2]) wrong("after a 'try' there must be an 'except' or a 'finally'");
            return to.kids.push_back(std::move(n));
        }
        if (take("with")) {
            Ptr   outer;
            Node* inner = nullptr;
            int   n     = 0;
            do {
                if (++n > 20) wrong("these are too many things for one 'with'");
                Ptr w = node(Is::With, l);
                w->kids.push_back(expression());
                w->kids.push_back(take("as") ? target() : nullptr);
                w->kids.push_back(nullptr);
                Node* raw = w.get();
                if (inner) {
                    w->op = 1;  // (it stands on the same line as the one around it)
                    Ptr b = node(Is::Block, l);
                    b->kids.push_back(std::move(w));
                    inner->kids[2] = std::move(b);
                } else {
                    outer = std::move(w);
                }
                inner = raw;
            } while (take(","));
            inner->kids[2] = block("at the end of the 'with' line");
            return to.kids.push_back(std::move(outer));
        }
        for (const char* w : {"elif", "else", "except", "finally"})
            if (at(w)) wrong(std::string("this '") + w + "' has no 'if' or 'try' before it at the same indentation");
        line(to);
    }
    Ptr otherwise(bool elifs) {
        const int l = now().line;
        const Level deeper(blocks_, kMostBlocks, l);
        if (elifs && take("elif")) {
            Ptr c = expression();
            Ptr n = node(Is::If, l, std::move(c), block("after the condition of 'elif'"));
            n->kids.push_back(otherwise(true));
            Ptr b = node(Is::Block, l);
            b->kids.push_back(std::move(n));
            return b;
        }
        return take("else") ? block("after 'else'") : nullptr;
    }
    Ptr function(int l) {
        Ptr n   = node(Is::Def, l);
        n->text = name();
        need("(", "after the name of the function");
        parameters(*n, ")");
        need(")", "after the parameters");
        if (take("->")) hint(n->hints, "return");
        auto* const outer = std::exchange(notes_, nullptr);
        n->kids.push_back(block("at the end of the 'def' line"));
        notes_ = outer;
        return n;
    }
    // What a name is said to be, as Python writes it: list[int], int | None. It is only read when somebody asks for it.
    void hint(std::vector<std::pair<std::string, std::string>>& all, const std::string& of) {
        const size_t from = i_;
        expression();
        if (m_.language != Language::Python) return;
        std::string s;
        bool        wordy = false;
        for (size_t k = from; k < i_; ++k) {
            const Token& t    = t_[k];
            const bool   word = t.kind == Tok::Name || t.kind == Tok::Whole || t.kind == Tok::Broken || t.kind == Tok::Text;
            if (word && (wordy || (!s.empty() && (s.back() == ')' || s.back() == ']')))) s += ' ';
            if (t.kind == Tok::Text) s += m_.repr(m_.str(t.raw ? t.text : unescape(t.text)));
            else if (t.text == ",") s += ", ";
            else if (t.text == "|" || t.text == "+" || t.text == "-" || t.text == "*") s += " " + t.text + " ";
            else s += t.text;
            wordy = word;
        }
        all.emplace_back(of, s);
    }
    // Its names: those that can be given without one, that of *args, those that can only be given by name, that of **more. Before its
    // body are the values of the first kind, and then one for each of the third (or none).
    void parameters(Node& n, const char* end) {
        bool star = false;
        while (!at(end)) {
            if (n.more) wrong("after **" + n.names.back() + " there can be no other parameter");
            if (take("/")) {  // (those before it have no names for the outside)
                if (!take(",")) break;
                continue;
            }
            const bool all = take("**"), row = !all && take("*");
            if (row && star) wrong("only one * can stand among the parameters");
            star = star || row;
            if (row && take(",")) {
                if (at(end) || at("**")) wrong("after a lone * there must be a parameter with a name");
                continue;
            }
            n.more = all, n.rest = n.rest || row;
            n.names.push_back(name());
            for (size_t i = 0; i + 1 < n.names.size(); ++i)
                if (n.names[i] == n.names.back()) wrong("two parameters have the name '" + n.names[i] + "'");
            if (*end == ')' && take(":")) hint(n.hints, n.names.back());
            if (star && !row && !all) {
                ++n.only;
                n.kids.push_back(take("=") ? expression() : nullptr);
            } else if (!row && !all && take("=")) {
                n.kids.push_back(expression()), ++n.op;
            } else if (n.op > 0 && !row && !all) {
                wrong("a parameter without a value cannot come after one that has a value");
            }
            if (!take(",")) break;
        }
    }
    void line(Node& to) {
        do {
            if (now().kind == Tok::Line) break;
            small(to);
        } while (take(";"));
        endLine();
    }
    void small(Node& to) {
        const int l = now().line;
        auto      add = [&to](Ptr n) { to.kids.push_back(std::move(n)); };
        if (take("pass")) return add(node(Is::Pass, l));
        if (take("break")) return add(node(Is::Break, l));
        if (take("continue")) return add(node(Is::Continue, l));
        if (take("return")) {
            Ptr v = now().kind == Tok::Line || at(";") ? nullptr : expressions();
            Ptr n = node(Is::Return, l);
            n->kids.push_back(std::move(v));
            return add(std::move(n));
        }
        if (take("import")) {
            do {
                Ptr n = node(Is::Import, l);
                n->text = dotted();
                if (take("as")) n->names.push_back(name());
                add(std::move(n));
            } while (take(","));
            return;
        }
        if (take("from")) {
            Ptr n = node(Is::From, l);
            while (at(".") || at("...")) n->text += now().text, ++i_;  // (from the folder in which this file itself lies)
            if (n->text.empty() || !at("import")) n->text += dotted();
            need("import", "after the name of the module");
            if (take("*")) return add(std::move(n));
            const bool open = take("(");
            do {
                if (open && at(")")) break;
                const std::string what = name();
                n->names.push_back(what);
                n->names.push_back(take("as") ? name() : what);
            } while (take(","));
            if (open) need(")", "after the imported names");
            return add(std::move(n));
        }
        if (at("global") || at("nonlocal")) {
            Ptr n = node(at("global") ? Is::Global : Is::Nonlocal, l);
            ++i_;
            do n->names.push_back(name());
            while (take(","));
            return add(std::move(n));
        }
        if (take("raise")) {
            Ptr v = now().kind == Tok::Line || at(";") ? nullptr : expression();
            if (take("from")) expression();
            Ptr n = node(Is::Raise, l);
            n->kids.push_back(std::move(v));
            return add(std::move(n));
        }
        if (take("del")) {
            Ptr n = node(Is::Del, l);
            do n->kids.push_back(target());
            while (take(","));
            return add(std::move(n));
        }
        if (take("assert")) {
            Ptr n = node(Is::Assert, l);
            n->kids.push_back(expression());
            n->kids.push_back(take(",") ? expression() : nullptr);
            return add(std::move(n));
        }
        if (at("print") && (ahead().kind == Tok::Text || ahead().kind == Tok::Name || ahead().kind == Tok::Whole)) wrong("print needs brackets in Python 3: print(...)");
        Ptr e = expressions();
        if (take(":")) {  // x: int = 5
            std::vector<std::pair<std::string, std::string>> none;
            hint(notes_ && e->is == Is::Name ? *notes_ : none, e->text);
            if (!at("=")) return;
        }
        static const struct {
            const char* sign;
            int         op;
        } kChanges[] = {{"+=", kAdd}, {"-=", kSub}, {"*=", kMul}, {"/=", kDiv}, {"//=", kFloor}, {"%=", kMod}, {"**=", kPow}, {"&=", kAnd}, {"|=", kOr}, {"^=", kXor}, {"<<=", kShl}, {">>=", kShr}, {"@=", kAt}};
        for (const auto& c : kChanges) {
            if (!take(c.sign)) continue;
            if (e->is == Is::Slice) {  // a[1:3] += x: the from:to:step as an index
                Ptr cut = node(Is::Cut, l);
                for (size_t k = 1; k < 4; ++k) cut->kids.push_back(std::move(e->kids[k]));
                e->is = Is::Item, e->kids.resize(1), e->kids.push_back(std::move(cut));
            }
            if (e->is != Is::Name && e->is != Is::Attr && e->is != Is::Item) throw Oops{l, std::string("what stands before ") + c.sign + " cannot be changed"};
            Ptr n = node(Is::Change, l, std::move(e), expressions());
            n->op = c.op;
            return add(std::move(n));
        }
        if (!at("=")) {
            if (e->is == Is::Name && e->text == "match" && now().kind != Tok::Line) wrong("'match' is not supported here: use if and elif");
            if (e->is == Is::Name && (now().kind == Tok::Name || now().kind == Tok::Whole || now().kind == Tok::Text)) wrong("two names or values stand side by side: '" + e->text + "' and " + here());
            return add(node(Is::Expr, l, std::move(e)));
        }
        Ptr n = node(Is::Assign, l);
        n->kids.push_back(std::move(e));
        while (take("=")) n->kids.push_back(expressions());
        for (size_t i = 0; i + 1 < n->kids.size(); ++i) canHold(*n->kids[i]);
        add(std::move(n));
    }
    std::string dotted() {
        std::string s = name();
        while (take(".")) s += "." + name();
        return s;
    }
    void canHold(const Node& n) const {
        if (n.is == Is::Name || n.is == Is::Attr || n.is == Is::Item || n.is == Is::Slice) return;
        if ((n.is == Is::Tuple || n.is == Is::List) && !n.kids.empty()) {
            int stars = 0;
            for (const Ptr& k : n.kids) stars += k->is == Is::Spread ? 1 : 0, canHold(k->is == Is::Spread ? *k->kids[0] : *k);
            if (stars > 1) throw Oops{n.line, "only one name before the = can have a *"};
            return;
        }
        throw Oops{n.line, n.is == Is::Compare ? "to compare, write ==; to give a value, one name must stand before the =" : "what stands before the = cannot be given a value"};
    }
    Ptr target() {
        Ptr e = postfix();
        canHold(*e);
        return e;
    }
    Ptr targets() {
        const int l = now().line;
        Ptr       e = target();
        if (!at(",")) return e;
        Ptr all = node(Is::Tuple, l);
        all->kids.push_back(std::move(e));
        while (take(",") && !at("in")) {
            const bool star = take("*");
            Ptr        next = target();
            all->kids.push_back(star ? node(Is::Spread, l, std::move(next)) : std::move(next));
        }
        canHold(*all);
        return all;
    }

    // ---- Expressions
    Ptr expressions() {  // a, b, c is a tuple
        const int l   = now().line;
        if (take("yield")) {
            Ptr n = node(Is::Yield, l);
            if (take("from")) n->op = 1, n->kids.push_back(expression());
            else n->kids.push_back(now().kind == Tok::Line || now().kind == Tok::End || at(")") || at("=") || at(";") ? nullptr : expressions());
            return measured(std::move(n));
        }
        Ptr       all = node(Is::Tuple, l);
        Ptr       e   = element(*all);
        if (!at(",")) {
            if (all->op) wrong("a *list can only stand in a call, in [ ] or between commas");
            return e;
        }
        all->kids.push_back(std::move(e));
        while (take(",")) {
            if (now().kind == Tok::Line || now().kind == Tok::End || at("=") || at(")") || at(":") || at(";")) break;
            all->kids.push_back(element(*all));
        }
        return all;
    }
    Ptr expression() {
        const int   l = now().line;
        const Level deeper(depth_, kMostBrackets, l);
        Ptr         e;
        if (take("lambda")) {
            e = node(Is::Lambda, l);
            parameters(*e, ":");
            need(":", "after the parameters of 'lambda'");
            e->kids.push_back(expression());
        } else {
            e = either();
            if (take("if")) {
                Ptr c = either();
                need("else", "in 'a if condition else b'");
                e = node(Is::IfElse, l, std::move(c), std::move(e), expression());
            }
            if (at(":=")) {
                if (e->is != Is::Name) wrong("only a name can stand before :=");
                ++i_;
                Ptr w   = node(Is::Walrus, l, expression());
                w->text = e->text;
                e       = std::move(w);
            }
        }
        return measured(std::move(e));
    }
    Ptr either() {
        Ptr a = both();
        while (at("or")) {
            const int l = t_[i_++].line;
            a = node(Is::Or, l, std::move(a), both());
        }
        return a;
    }
    Ptr both() {
        Ptr a = denied();
        while (at("and")) {
            const int l = t_[i_++].line;
            a = node(Is::And, l, std::move(a), denied());
        }
        return a;
    }
    Ptr denied() {
        const int l = now().line;
        if (take("not")) {
            const Level deeper(depth_, kMostBrackets, l);
            return node(Is::Not, l, denied());
        }
        Ptr a = binary(1);
        Ptr n;
        for (;;) {
            int op;
            if (at("==")) op = kEqual;
            else if (at("!=")) op = kNotEqual;
            else if (at("<")) op = kLess;
            else if (at("<=")) op = kLessEqual;
            else if (at(">")) op = kGreater;
            else if (at(">=")) op = kGreaterEqual;
            else if (at("in")) op = kIn;
            else if (at("is")) op = kIs;
            else if (at("not") && ahead().text == "in") op = kNotIn, ++i_;
            else break;
            ++i_;
            if (op == kIs && take("not")) op = kIsNot;
            if (!n) n = node(Is::Compare, l, std::move(a));
            n->ops.push_back(op);
            n->kids.push_back(binary(1));
        }
        return n ? std::move(n) : std::move(a);
    }
    Ptr binary(int least) {
        static const struct {
            const char* sign;
            int         op, level;
        } kOps[] = {{"|", kOr, 1}, {"^", kXor, 2}, {"&", kAnd, 3}, {"<<", kShl, 4}, {">>", kShr, 4}, {"+", kAdd, 5}, {"-", kSub, 5}, {"*", kMul, 6}, {"/", kDiv, 6}, {"//", kFloor, 6}, {"%", kMod, 6}, {"@", kAt, 6}};
        Ptr a = unary();
        for (;;) {
            const auto* o = std::find_if(std::begin(kOps), std::end(kOps), [this](const auto& k) { return now().kind == Tok::Sign && now().text == k.sign; });
            if (o == std::end(kOps) || o->level < least) return a;
            const int l = t_[i_++].line;
            Ptr       b = binary(o->level + 1);
            a           = node(Is::Binary, l, std::move(a), std::move(b));
            a->op       = o->op;
        }
    }
    Ptr unary() {
        const int  l = now().line;
        const bool minus = at("-"), plus = at("+"), invert = at("~");
        if (minus || plus || invert) {
            const Level deeper(depth_, kMostBrackets, l);
            ++i_;
            Ptr a = unary();
            if (minus && a->is == Is::Const && a->value.t == Value::tInt) return a->value = Value::of(-a->value.i), std::move(a);
            if (minus && a->is == Is::Const && a->value.t == Value::tFloat) return a->value = Value::of(-a->value.f), std::move(a);
            return node(minus ? Is::Minus : plus ? Is::Plus : Is::Invert, l, std::move(a));
        }
        Ptr a = postfix();
        if (at("**")) {
            const Level deeper(depth_, kMostBrackets, l);
            ++i_;
            a     = node(Is::Binary, l, std::move(a), unary());
            a->op = kPow;
        }
        return a;
    }
    Ptr postfix() {
        if (at("await")) {
            const int   line = t_[i_++].line;
            const Level deeper(depth_, kMostBrackets, line);
            return node(Is::Await, line, postfix());
        }
        Ptr a = atom();
        for (;;) {
            const int l = now().line;
            if (take(".")) {
                a       = node(Is::Attr, l, std::move(a));
                a->text = now().kind == Tok::Name ? t_[i_++].text : name();
            } else if (take("(")) {
                a = node(Is::Call, l, std::move(a));
                arguments(*a);
            } else if (take("[")) {
                a = index(std::move(a), l);
            } else {
                return a;
            }
        }
    }
    // What stands in a[ ]: an index, from:to:step, or several of these (which only arrays take).
    Ptr index(Ptr of, int l) {
        Ptr  all   = node(Is::Tuple, l);
        bool comma = false;
        while (!at("]")) {
            Ptr  part[3];
            int  n     = 0;
            bool slice = false;
            const int from = now().line;
            while (!at("]") && !at(",")) {
                if (at(":")) {
                    slice = true, ++i_;
                    if (++n > 2) wrong("a slice has at most three parts: a[from:to:step]");
                    continue;
                }
                if (part[n]) wrong("a ']' is missing; there is " + here() + " instead");
                part[n] = slice ? expression() : element(*all);
            }
            if (!slice && !part[0]) wrong("the index is missing in the [ ]");
            if (slice) {
                Ptr cut = node(Is::Cut, from);
                for (Ptr& p : part) cut->kids.push_back(std::move(p));
                all->kids.push_back(std::move(cut));
            } else {
                all->kids.push_back(std::move(part[0]));
            }
            if (!take(",")) break;
            comma = true;
        }
        need("]", "after the index");
        if (all->kids.empty()) wrong("the index is missing in the [ ]");
        const bool alone = !comma && all->kids[0]->is != Is::Spread, cut = alone && all->kids[0]->is == Is::Cut;
        Ptr        r     = node(cut ? Is::Slice : Is::Item, l, std::move(of));
        if (cut)
            for (Ptr& p : all->kids[0]->kids) r->kids.push_back(std::move(p));
        else r->kids.push_back(alone ? std::move(all->kids[0]) : std::move(all));
        return r;
    }
    // An argument or an element, or all those of a *list: then 'of' is put together piece by piece.
    Ptr element(Node& of) {
        const int l = now().line;
        if (!take("*")) return expression();
        of.op = 1;
        Ptr e = expression();
        return node(Is::Spread, l, std::move(e));
    }
    void arguments(Node& call) {
        while (!at(")")) {
            if (take("**")) {  // f(**more)
                call.around.push_back(expression());
                if (!take(",")) break;
                continue;
            }
            if (now().kind == Tok::Name && ahead().kind == Tok::Sign && ahead().text == "=") {
                call.names.push_back(name()), ++i_;
                call.kids.push_back(expression());
            } else {
                if (!at("*") && (!call.names.empty() || !call.around.empty())) wrong("an argument without a name cannot come after one with a name");
                const int l = now().line;
                Ptr       e = element(call);
                if (!call.names.empty()) {  // f(a=1, *more)
                    call.kids.insert(call.kids.end() - static_cast<std::ptrdiff_t>(call.names.size()), std::move(e));
                    if (!take(",")) break;
                    continue;
                }
                if (at("for")) {  // sum(x for x in y): all of them at once, if that function wants all of them
                    static const std::set<std::string> kAll = {"sum", "any", "all", "min", "max", "sorted", "list", "tuple", "set", "dict", "bytes", "bytearray", "join", "extend", "update"};
                    const Node&                        f    = *call.kids[0];
                    e = comprehension(std::move(e), nullptr, l);
                    if ((f.is != Is::Name && f.is != Is::Attr) || !kAll.count(f.text)) e = lazy(std::move(e), l);
                }
                call.kids.push_back(std::move(e));
            }
            if (!take(",")) break;
        }
        need(")", "after the arguments, or a ',' between them");
    }
    // [value for x in y if z], after its value has been read.
    Ptr comprehension(Ptr value, Ptr second, int l) {
        Ptr n = node(second ? Is::DictOf : Is::ListOf, l);
        n->kids.push_back(std::move(value));
        if (second) n->kids.push_back(std::move(second));
        const size_t first = n->kids.size();
        while (take("for")) {
            Ptr c = node(Is::Clause, l);
            c->kids.push_back(targets());
            need("in", "after the name in 'for'");
            c->kids.push_back(either());
            while (take("if")) c->kids.push_back(either());
            n->kids.push_back(std::move(c));
        }
        // Its names are its own.
        for (size_t k = first; k < n->kids.size(); ++k) {
            std::vector<std::string> own;
            targetNames(n->kids[k]->kids[0].get(), own);
            for (const std::string& s : own) {
                if (s.find('.') != std::string::npos) continue;
                const std::string to = s + "." + std::to_string(++hidden_);
                for (size_t j = 0; j < n->kids.size(); ++j) {
                    if (j < first || j > k) rename(n->kids[j].get(), s, to);
                    else if (j == k)
                        for (size_t q = 0; q < n->kids[j]->kids.size(); ++q)
                            if (q != 1) rename(n->kids[j]->kids[q].get(), s, to);
                }
            }
        }
        return n;
    }
    // (value for x in y if z) is a function with a 'yield' in it, which is called with y at once.
    Ptr lazy(Ptr all, int l) {
        const std::string through = "." + std::to_string(++hidden_);
        Ptr               n = node(Is::Lambda, l), body = node(Is::Block, l);
        Node*             to = body.get();
        Ptr               first;
        for (size_t k = 1; k < all->kids.size(); ++k) {
            Node& c = *all->kids[k];
            if (k == 1) {
                first          = std::move(c.kids[1]);
                c.kids[1]      = node(Is::Name, l);
                c.kids[1]->text = through;
            }
            Ptr loop = node(Is::For, l, std::move(c.kids[0]), std::move(c.kids[1]));
            loop->kids.push_back(node(Is::Block, l)), loop->kids.push_back(nullptr);
            Node* in = loop->kids[2].get();
            to->kids.push_back(std::move(loop));
            for (size_t i = 2; i < c.kids.size(); ++i) {
                Ptr yes = node(Is::If, l, std::move(c.kids[i]), node(Is::Block, l));
                yes->kids.push_back(nullptr);
                Node* deeper = yes->kids[1].get();
                in->kids.push_back(std::move(yes));
                in = deeper;
            }
            to = in;
        }
        Ptr gives = node(Is::Yield, l);
        gives->kids.push_back(std::move(all->kids[0]));
        to->kids.push_back(node(Is::Expr, l, std::move(gives)));
        n->text = "<genexpr>", n->names.push_back(through), n->kids.push_back(std::move(body));
        Ptr call = node(Is::Call, l, std::move(n));
        call->kids.push_back(std::move(first));
        return measured(std::move(call));
    }
    Ptr atom() {
        const Token t = now();
        if (t.kind == Tok::Text) return text();
        if (t.kind == Tok::Whole || t.kind == Tok::Broken) {
            ++i_;
            Ptr n = node(Is::Const, t.line);
            if (t.turned) n->value = complexOf(m_, 0.0, std::strtod(t.text.c_str(), nullptr));
            else if (t.kind == Tok::Broken) n->value = Value::of(std::strtod(t.text.c_str(), nullptr));
            else {
                const bool  based = t.text.size() > 1 && t.text[0] == '0' && !isDigit(t.text[1]);
                const char  b     = based ? static_cast<char>(t.text[1] | 32) : 'd';
                char*       end   = nullptr;
                errno             = 0;
                const long long v = std::strtoll(t.text.c_str() + (based ? 2 : 0), &end, b == 'x' ? 16 : b == 'b' ? 2 : b == 'o' ? 8 : 10);
                if (*end || (based && t.text.size() < 3)) throw Oops{t.line, "this is not a number: " + t.text};
                if (errno == ERANGE) throw Oops{t.line, "whole numbers end at 9.2e18 here"};
                if (!based && t.text.size() > 1 && t.text[0] == '0' && v != 0) throw Oops{t.line, "a number does not begin with 0 in Python"};
                n->value = Value::of(v);
            }
            return n;
        }
        if (take("(")) {
            if (take(")")) return node(Is::Tuple, t.line);
            Ptr e = expressions();
            if (at("for")) e = lazy(comprehension(std::move(e), nullptr, t.line), t.line);
            need(")", "after what stands in the brackets");
            return e;
        }
        if (take("[")) {
            Ptr n = node(Is::List, t.line);
            while (!at("]")) {
                n->kids.push_back(element(*n));
                if (at("for") && n->kids.size() == 1) {
                    n = comprehension(std::move(n->kids[0]), nullptr, t.line);
                    break;
                }
                if (!take(",")) break;
            }
            need("]", "after the elements of the list, or a ',' between them");
            return n;
        }
        if (take("{")) {
            Ptr n = node(Is::Dict, t.line);
            while (!at("}")) {
                if (take("**")) {  // {**a, ...}: all that is in a
                    n->kids.push_back(nullptr), n->kids.push_back(expression()), n->op = 1;
                    if (!take(",")) break;
                    continue;
                }
                Ptr k = n->kids.empty() ? element(*n) : expression();
                if (n->kids.empty() && (n->op || at(",") || at("}") || at("for"))) return row(std::move(n), std::move(k), t.line);
                if (!at(":")) wrong("a ':' is missing between the key and its value");
                ++i_;
                Ptr v = expression();
                if (at("for") && n->kids.empty()) {
                    n = comprehension(std::move(k), std::move(v), t.line);
                    break;
                }
                n->kids.push_back(std::move(k)), n->kids.push_back(std::move(v));
                if (!take(",")) break;
            }
            need("}", "after the entries, or a ',' between them");
            return n;
        }
        if (t.kind == Tok::Name) {
            const bool yes = t.text == "True", no = t.text == "False", none = t.text == "None";
            if (yes || no || none) {
                ++i_;
                Ptr n    = node(Is::Const, t.line);
                n->value = none ? Value::none() : Value::of(yes);
                return n;
            }
            Ptr n   = node(Is::Name, t.line);
            n->text = name();
            return n;
        }
        if (take("...")) {
            Ptr n   = node(Is::Name, t.line);
            n->text = "Ellipsis";
            return n;
        }
        if (at("*")) wrong("a *list is only supported in a call and in [ ]");
        wrong("something is missing here; there is " + here());
    }
    // {a, b, c} or {x for x in y}, after its first element has been read.
    Ptr row(Ptr n, Ptr first, int l) {
        n->is = Is::Set;
        if (at("for")) {
            n->kids.push_back(comprehension(std::move(first), nullptr, l));
            n->op = 2;
        } else {
            n->kids.push_back(std::move(first));
            while (take(",") && !at("}")) n->kids.push_back(element(*n));
        }
        need("}", "after the elements, or a ',' between them");
        return n;
    }
    Ptr constant(const std::string& s, int l) {
        Ptr n    = node(Is::Const, l);
        n->value = m_.str(s);
        return n;
    }
    Ptr text() {  // texts side by side are one
        const int        l = now().line;
        std::vector<Ptr> parts;
        std::string      plain;
        bool             joined = false;
        const bool       bytes  = now().bytes;
        auto             flush  = [&] {
            if (!plain.empty()) parts.push_back(constant(plain, l));
            plain.clear();
        };
        for (; now().kind == Tok::Text; ++i_) {
            const Token& t = now();
            if (t.bytes != bytes) wrong("bytes (b\"...\") and a text cannot stand side by side");
            if (bytes && std::any_of(t.text.begin(), t.text.end(), [](char c) { return (c & 0x80) != 0; })) wrong("bytes can only be written with ASCII characters: a \"...\".encode() has others too");
            if (!t.format) plain += t.raw ? t.text : unescape(t.text, bytes);
            else joined = true, pieces(t.text, t.raw, t.line, plain, parts, flush);
        }
        if (bytes) {
            Ptr n    = node(Is::Const, l);
            n->value = m_.data(plain);
            return n;
        }
        if (!joined) return constant(plain, l);
        flush();
        Ptr n  = node(Is::Joined, l);
        n->kids = std::move(parts);
        return n;
    }
    // What a f"..." is made of: text and {values}.
    void pieces(const std::string& s, bool raw, int l, std::string& plain, std::vector<Ptr>& parts, const std::function<void()>& flush) {
        std::string run;
        auto        settle = [&] { plain += raw ? run : unescape(run), run.clear(); };
        for (size_t i = 0; i < s.size(); ++i) {
            if ((s[i] == '{' || s[i] == '}') && i + 1 < s.size() && s[i + 1] == s[i]) {
                run += s[i++];
                continue;
            }
            if (s[i] == '}') throw Oops{l, "there is a '}' without its '{' in this text (a plain one is written }})"};
            if (s[i] != '{') {
                run += s[i];
                continue;
            }
            // The expression ends at a '}', a ':' or a '!r' that is in no bracket and no text.
            int    open = 0;
            char   quote = 0;
            size_t j = i + 1;
            for (; j < s.size(); ++j) {
                const char c = s[j];
                if (quote) quote = c == quote ? '\0' : quote;
                else if (c == '"' || c == '\'') quote = c;
                else if (std::strchr("([{", c)) ++open;
                else if (open > 0 && std::strchr(")]}", c)) --open;
                else if (open == 0 && (c == '}' || c == ':' || (c == '!' && j + 1 < s.size() && s[j + 1] != '='))) break;
            }
            if (j >= s.size()) throw Oops{l, "there is a '{' without its '}' in this text (a plain one is written {{)"};
            std::string e = s.substr(i + 1, j - i - 1);
            size_t      last = e.find_last_not_of(" ");
            settle();
            if (last != std::string::npos && e[last] == '=' && (last == 0 || !std::strchr("=!<>", e[last - 1]))) plain += e, e.resize(last), last = 0;  // {x=}
            else last = 1;
            if (e.find_first_not_of(" ") == std::string::npos) throw Oops{l, "the { } in this text is empty"};
            flush();
            Ptr shown = node(Is::Shown, l);
            shown->kids.push_back(Parser(words(e, l, true), m_, hidden_).alone());
            shown->kids.push_back(nullptr);
            if (s[j] == '!') {
                shown->op = s[j + 1] == 'r' || s[j + 1] == 'a' ? 1 : 2, j += 2;
                if (j >= s.size() || (s[j] != ':' && s[j] != '}')) throw Oops{l, "after ! there must be r or s in this text"};
            } else if (last == 0 && s[j] == '}') {
                shown->op = 1;
            }
            if (s[j] == ':') {  // how it is to be written; it may have { } of its own
                size_t k = j + 1;
                for (open = 0; k < s.size() && (s[k] != '}' || open > 0); ++k) open += s[k] == '{' ? 1 : s[k] == '}' ? -1 : 0;
                if (k >= s.size()) throw Oops{l, "there is a '{' without its '}' in this text"};
                Ptr              spec = node(Is::Joined, l);
                std::string      p;
                std::vector<Ptr> q;
                auto             put = [&] {
                    if (!p.empty()) q.push_back(constant(p, l));
                    p.clear();
                };
                pieces(s.substr(j + 1, k - j - 1), raw, l, p, q, put);
                put();
                spec->kids     = std::move(q);
                shown->kids[1] = std::move(spec);
                j              = k;
            }
            parts.push_back(std::move(shown));
            i = j;
        }
        settle();
    }

    std::vector<Token> t_;
    Machine&           m_;
    int&               hidden_;
    size_t             i_     = 0;
    int                depth_ = 0, blocks_ = 0;
    std::vector<std::pair<std::string, std::string>>* notes_ = nullptr;  // of the class that is being read: the names that have a type (a dataclass needs them)
    static constexpr int kMostBrackets = 120, kMostBlocks = 400;  // (an elif counts as a block: it is the 'else' of the one before)
};

// ---- Whose is a name? ------------------------------------------------------------------------------------------------------------
struct Scope {
    Scope*                   outer = nullptr;  // the function around it; null: the program itself
    std::vector<std::string> locals;           // the parameters first
    std::set<std::string>    set, used, global, nonlocal, boxed;
    std::vector<std::string> free;
    int                      params = 0, firstFree = 0, line = 0;
    bool                     async = false, gives = false;  // an 'async def'; it has a 'yield'
    std::vector<Scope*>      inner;
    int                      slot(const std::string& s) const {
        for (size_t i = 0; i < locals.size(); ++i)
            if (locals[i] == s) return static_cast<int>(i);
        return -1;
    }
    bool has(const std::string& s) const { return set.count(s) && !global.count(s) && !nonlocal.count(s); }
};

class Writer {
public:
    Writer(Machine& m, int& hidden, std::string space = "", bool own = false) : m_(m), hidden_(hidden), space_(std::move(space)), own_(own) {}
    int program(Node& all, bool gives = false) {  // which code it has become; gives: it is an expression, and that is the result
        scopes_.push_back(std::make_unique<Scope>());
        Scope* top = scopes_.back().get();
        look(&all, *top);
        if (gives_ && space_ != "_lazy") imports.push_back("_lazy");
        for (Scope* s : top->inner) settle(*s);
        const size_t at = m_.program.code.size();
        m_.program.code.emplace_back();
        Code c;
        c.name = space_.empty() ? "the program" : space_;
        code_ = &c, scope_ = top;
        if (gives_ && space_ != "_lazy") import("_lazy"), emit(oPop);  // enumerate() and the like for generators
        if (const Value* const text = gives ? nullptr : explained(all)) constant(*text), emit(oSetGlobal, everywhere("__doc__"));
        if (gives) value(all);
        else statements(all), constant(Value::none());
        emit(oReturn);
        m_.program.code[at] = std::move(c);
        return static_cast<int>(at);
    }
    std::vector<std::string> imports;  // the modules that it wants

private:
    // ---- Names
    void setName(const std::string& s, Scope& in) { in.set.insert(s); }
    void look(Node* n, Scope& in) {
        if (!n) return;
        std::vector<std::string> names;
        switch (n->is) {
            case Is::Name:
                in.used.insert(n->text);
                if ((n->text == "super" || n->text == "__class__") && !around_.first.empty()) in.used.insert(around_.first), in.used.insert(around_.second);
                return;
            case Is::Yield:
                if (!in.outer) throw Oops{n->line, "'yield' can only stand in a function"};
                if (in.async) throw Oops{n->line, "a 'yield' in an 'async def' is not supported here"};
                in.gives = gives_ = true;
                break;
            case Is::Await: awaits(*n, in); break;
            case Is::Assign:
                for (size_t i = 0; i + 1 < n->kids.size(); ++i) targetNames(n->kids[i].get(), names);
                break;
            case Is::Change: case Is::For: case Is::Clause:
                if (n->async) awaits(*n, in);
                targetNames(n->kids[0].get(), names);
                break;
            case Is::With:
                if (n->async) awaits(*n, in);
                targetNames(n->kids[1].get(), names);
                break;
            case Is::Del:
                for (const Ptr& k : n->kids) targetNames(k.get(), names);
                break;
            case Is::Walrus: names.push_back(n->text); break;
            case Is::Except: if (!n->text.empty()) names.push_back(n->text); break;
            case Is::Import:
                names.push_back(n->names.empty() ? n->text.substr(0, n->text.find('.')) : n->names[0]);
                imports.push_back(n->text);
                break;
            case Is::From:
                if (n->text[0] == '.') n->text = seenHere(n->text, n->line);
                imports.push_back(n->text);
                for (size_t i = 0; i < n->names.size(); i += 2) imports.push_back(n->text + "." + n->names[i]);
                for (size_t i = 1; i < n->names.size(); i += 2) names.push_back(n->names[i]);
                if (n->names.empty() && in.outer) throw Oops{n->line, "'from ... import *' can only stand outside of functions"};
                break;
            case Is::Global: case Is::Nonlocal:
                for (const std::string& s : n->names) (n->is == Is::Global ? in.global : in.nonlocal).insert(s);
                if (n->is == Is::Nonlocal && !in.outer) throw Oops{n->line, "'nonlocal' can only stand in a function"};
                in.line = n->line;
                return;
            case Is::Class: {
                const std::string of = n->text + "." + std::to_string(++hidden_);  // (where it stands while it is being made, and for its methods)
                setName(n->text, in), setName(of, in);
                variables_[n] = of;
                look(n->kids[0].get(), in);
                for (Ptr& k : n->around) look(k.get(), in);
                // Its own names are its attributes, not variables.
                const std::set<std::string> known = in.set;
                const std::string           was   = std::exchange(within_, of);
                look(n->kids[1].get(), in);
                within_ = was;
                for (auto it = in.set.begin(); it != in.set.end();) it = it->find('.') == std::string::npos && !known.count(*it) ? in.set.erase(it) : std::next(it);
                return;
            }
            case Is::Def:
                if (!within_.empty()) {
                    // (Better a clear word than a program that means something else here.)
                    static const std::set<std::string> kKnown = {
                        "__init__", "__str__", "__repr__", "__enter__", "__exit__", "__call__", "__len__", "__bool__", "__iter__", "__next__", "__contains__", "__getitem__",
                        "__setitem__", "__delitem__", "__eq__", "__ne__", "__lt__", "__le__", "__gt__", "__ge__", "__neg__", "__add__", "__sub__", "__mul__", "__truediv__",
                        "__floordiv__", "__mod__", "__pow__", "__and__", "__or__", "__xor__", "__lshift__", "__rshift__", "__radd__", "__rsub__", "__rmul__", "__rtruediv__", "__iadd__",
                        "__isub__", "__imul__", "__itruediv__", "__rfloordiv__", "__rmod__", "__rpow__", "__rand__", "__ror__", "__rxor__", "__rlshift__", "__rrshift__",
                        "__ifloordiv__", "__imod__", "__ipow__", "__iand__", "__ior__", "__ixor__", "__ilshift__", "__irshift__", "__pos__", "__invert__", "__abs__", "__int__",
                        "__float__", "__round__", "__hash__", "__bytes__", "__format__", "__reversed__", "__getattr__", "__setattr__", "__del__", "__init_subclass__", "__call_class__",
                        "__fspath__", "__index__", "__html__", "__copy__", "__deepcopy__", "__post_init__", "__array__", "__aenter__", "__aexit__", "__aiter__", "__anext__",
                        "__await__", "__rmatmul__", "__imatmul__", "__get__", "__set__", "__delete__", "__set_name__", "__delattr__", "__new__", "__divmod__", "__rdivmod__",
                        "__trunc__", "__floor__", "__ceil__", "__complex__", "__dir__", "__class_getitem__", "__length_hint__", "__mro_entries__", "__missing__",
                        "__reduce__", "__reduce_ex__", "__getstate__", "__setstate__", "__getnewargs__", "__getnewargs_ex__", "__sizeof__"};
                    if (n->text.size() > 4 && n->text.compare(0, 2, "__") == 0 && n->text.compare(n->text.size() - 2, 2, "__") == 0 && !kKnown.count(n->text))
                        throw Oops{n->line, "a class with a " + n->text + "() of its own is not supported here"};
                    attends(n->text);
                    const std::pair<std::string, std::string> was = std::exchange(around_, {within_, n->names.empty() ? "" : n->names[0]});
                    define(*n, in, true);
                    around_ = was;
                    return;
                }
                return define(*n, in, true);
            case Is::Lambda: return define(*n, in, false);
            default: break;
        }
        for (const std::string& s : names) {
            if (!within_.empty()) attends(s);  // (__get__ = another function)
            setName(s, in);
        }
        for (Ptr& k : n->kids) look(k.get(), in);
        if (n->is == Is::Call && n->kids[0]->is == Is::Name && n->kids[0]->text == "iter" && n->kids.size() == 3) gives_ = true;  // (iter(function, end))
        if (n->is == Is::Call)
            for (Ptr& k : n->around) look(k.get(), in);
    }
    void awaits(const Node& n, const Scope& in) {
        if (!in.async) throw Oops{n.line, n.is == Is::Await ? "'await' can only stand in an 'async def'" : "'async for' and 'async with' can only stand in an 'async def'"};
        gives_ = true;
    }
    // Of the methods with a special meaning, those that the machine only looks for if there are any.
    void attends(const std::string& method) {
        m_.sets = m_.sets || method == "__setattr__";
        m_.gets = m_.gets || method == "__get__" || method == "__set__" || method == "__delete__" || method == "__set_name__";
        m_.slots = m_.slots || method == "__slots__";
        if (method == "__new__") m_.news = gives_ = true;
    }
    void define(Node& f, Scope& in, bool named) {
        if (named) setName(f.text, in);
        for (Ptr& k : f.around) look(k.get(), in);
        for (size_t i = 0; i + 1 < f.kids.size(); ++i) look(f.kids[i].get(), in);  // the parameters' values belong outside
        scopes_.push_back(std::make_unique<Scope>());
        Scope& s = *scopes_.back();
        f.scope  = &s;
        in.inner.push_back(&s);
        s.outer = &in;
        s.line  = f.line;
        s.async = f.async;
        for (const std::string& p : f.names) s.locals.push_back(p), s.set.insert(p);
        s.params = static_cast<int>(f.names.size()) - (f.rest ? 1 : 0) - f.only - (f.more ? 1 : 0);
        const std::string was = std::exchange(within_, "");
        look(f.kids.back().get(), s);
        within_ = was;
        for (const std::string& g : s.global)
            if (s.slot(g) >= 0) throw Oops{f.line, "'" + g + "' is a parameter and global at once"};
    }
    // Names that a function takes from the ones around it; inner functions first.
    void settle(Scope& s) {
        for (Scope* k : s.inner) settle(*k);
        std::set<std::string> wanted = s.used;
        wanted.insert(s.nonlocal.begin(), s.nonlocal.end());
        for (Scope* k : s.inner) wanted.insert(k->free.begin(), k->free.end());
        for (const std::string& n : wanted) {
            if (s.has(n) || s.global.count(n)) {
                for (Scope* k : s.inner)
                    if (s.has(n) && std::find(k->free.begin(), k->free.end(), n) != k->free.end()) s.boxed.insert(n);
                continue;
            }
            for (Scope* o = s.outer; o && o->outer; o = o->outer) {
                if (!o->has(n)) continue;
                s.free.push_back(n);
                break;
            }
            if (s.nonlocal.count(n) && (s.free.empty() || s.free.back() != n)) throw Oops{s.line, "nonlocal '" + n + "': no function around this one has it"};
        }
        s.firstFree = static_cast<int>(s.locals.size());
        for (const std::string& n : s.free) s.locals.push_back(n);
        for (const std::string& n : s.set)
            if (s.has(n) && s.slot(n) < 0) s.locals.push_back(n);
    }

    // ---- Instructions
    int emit(Op op, int a = 0, int b = 0, int x = 0, int n = 0) {
        code_->ins.push_back({op, static_cast<unsigned char>(x), static_cast<unsigned short>(n), a, b});
        code_->lines.push_back(space_.empty() || own_ ? line_ : 0);
        return static_cast<int>(code_->ins.size()) - 1;
    }
    int  next() const { return static_cast<int>(code_->ins.size()); }
    void land(int jump) { code_->ins[static_cast<size_t>(jump)].a = next(); }
    Value hinted(const Node& n) {  // (from __future__ import annotations: then they stay texts)
        if (n.hints.empty()) return Value();
        Dict* const d    = m_.make<Dict>();
        const Value held = Value::of(static_cast<Object*>(d));
        for (const auto& [name, text] : n.hints) m_.store(*d, m_.str(name), m_.str((texts_ ? "\1" : "") + text));
        return held;
    }
    void constant(Value v) {
        m_.program.consts.push_back(std::move(v));
        emit(oConst, static_cast<int>(m_.program.consts.size()) - 1);
    }
    std::string fresh() {  // a variable of the translator's own
        const std::string s = "." + std::to_string(++hidden_);
        if (scope_->outer) scope_->locals.push_back(s), scope_->set.insert(s);
        return s;
    }
    // from .more import x: what module that is, seen from this one
    std::string seenHere(const std::string& s, int line) const {
        const size_t up = s.find_first_not_of('.') == std::string::npos ? s.size() : s.find_first_not_of('.');
        std::string  file, of = space_;
        const bool   folder = own_ && m_.ownModule(space_, &file) && file.size() > 11 && file.compare(file.size() - 11, 11, "__init__.py") == 0;
        for (size_t k = folder ? 1 : 0; k < up; ++k) {
            const size_t dot = of.rfind('.');
            if (of.empty() || (dot == std::string::npos && k + 1 < up)) of.clear();
            else of.erase(dot == std::string::npos ? 0 : dot);
        }
        if (of.empty()) throw Oops{line, "attempted relative import with no known parent package"};
        return up == s.size() ? of : of + "." + s.substr(up);
    }
    int  everywhere(const std::string& s) { return m_.name(space_.empty() ? s : space_ + ":" + s); }  // a variable of the program itself, or of the library
    void import(const std::string& s) {
        if (const Book* b = halfOf(s, m_.language); b && space_ != b->name) emit(oImport, m_.name(b->name)), emit(oPop);  // (the half of it that is written in Python)
        emit(oImport, m_.name(s));
    }
    bool inClass() const { return !classes_.empty() && classes_.back().scope == scope_; }  // right in a class, not in a function of it
    // The text at the beginning of a function, a class or a program that says what it is for.
    const Value* explained(const Node& body) const {
        if (m_.language != Language::Python || body.is != Is::Block || body.kids.empty()) return nullptr;
        const Node& first = *body.kids[0];
        return first.is == Is::Expr && first.kids[0]->is == Is::Const && first.kids[0]->value.is(Sort::Str) ? &first.kids[0]->value : nullptr;
    }
    void load(const std::string& s) {
        if (s == "__class__" && !method_.first.empty() && !inClass()) return load(method_.first);
        if (inClass() && classes_.back().names.count(s)) {
            const std::string of = classes_.back().variable;
            load(of);
            emit(oAttr, m_.name(s), 2);  // (as it stands there: a property, not what it gives)
            return;
        }
        const int k = scope_->outer && !scope_->global.count(s) ? scope_->slot(s) : -1;
        if (k < 0) emit(oGlobal, everywhere(s));
        else emit(isCell(s) ? oCell : oLocal, k);
    }
    void store(const std::string& s) {
        if (inClass() && s.find('.') == std::string::npos) {  // (names with a dot are the translator's own)
            load(classes_.back().variable), emit(oSetAttr, m_.name(s));
            classes_.back().names.insert(s);
            return;
        }
        const int k = scope_->outer && !scope_->global.count(s) ? scope_->slot(s) : -1;
        if (k < 0) emit(oSetGlobal, everywhere(s));
        else emit(isCell(s) ? oSetCell : oSetLocal, k);
    }
    bool isCell(const std::string& s) const { return scope_->boxed.count(s) || std::find(scope_->free.begin(), scope_->free.end(), s) != scope_->free.end(); }

    void storeTo(const Node& t) {  // gives the value on the stack to it
        line_ = t.line;
        switch (t.is) {
            case Is::Name: store(t.text); break;
            case Is::Attr: value(*t.kids[0]), emit(oSetAttr, m_.name(t.text)); break;
            case Is::Item: value(*t.kids[0]), value(*t.kids[1]), emit(oSetItem); break;
            case Is::Slice: slice(t), emit(oSetSlice); break;
            default: {
                int star = 0;  // which one gets a list of what the others leave, counted from 1
                for (size_t i = 0; i < t.kids.size(); ++i)
                    if (t.kids[i]->is == Is::Spread) star = static_cast<int>(i) + 1;
                emit(oUnpack, static_cast<int>(t.kids.size()), star);
                for (const Ptr& k : t.kids) storeTo(k->is == Is::Spread ? *k->kids[0] : *k);
            }
        }
    }

    void slice(const Node& n) {  // what is cut, and from where to where
        value(*n.kids[0]);
        for (size_t i = 1; i < 4; ++i) {
            if (n.kids[i]) value(*n.kids[i]);
            else constant(Value::none());
        }
    }
    void decorated(const Node& n) {  // what is on the stack, once its decorators are done with it
        for (size_t i = 0; i < n.around.size(); ++i) emit(oCall, 1, -1);
    }
    void function(const Node& f, const std::string& name) {
        for (const Ptr& k : f.around) value(*k);
        for (size_t i = 0; i + 1 < f.kids.size(); ++i) {
            if (f.kids[i]) value(*f.kids[i]);
            else constant(Value());  // (it has none)
        }
        const int id = static_cast<int>(m_.program.code.size());
        m_.program.code.emplace_back();
        Code   c;
        Code*  code  = code_;
        Scope* scope = scope_;
        std::vector<Block> blocks;
        std::swap(blocks, blocks_);
        const int         line = line_;
        const std::string path = std::exchange(path_, path_ + name + ".<locals>.");
        code_ = &c, scope_ = f.scope;
        c.name   = path + name;
        c.hints  = hinted(f);
        c.params = f.scope->params;
        c.rest   = f.rest;
        c.only   = f.only;
        c.more   = f.more;
        c.gives  = f.async ? 2 : f.scope->gives ? 1 : 0;
        if (const Value* const text = f.is == Is::Def ? explained(*f.kids.back()) : nullptr) c.doc = *text;
        for (int i = 0; i < c.params; ++i) c.paramNames.push_back(m_.name(f.names[static_cast<size_t>(i)]));
        for (int i = 0; i < c.only; ++i) c.paramNames.push_back(m_.name(f.names[static_cast<size_t>(c.params + (c.rest ? 1 : 0) + i)]));
        if (c.rest) c.rests.push_back(m_.name(f.names[static_cast<size_t>(c.params)]));
        if (c.more) c.rests.push_back(m_.name(f.names.back()));
        c.firstFree = f.scope->firstFree;
        for (const std::string& n : f.scope->free) c.free.push_back(scope->slot(n));
        for (const std::string& n : f.scope->boxed) c.boxed.push_back(f.scope->slot(n));
        if (f.is == Is::Lambda && f.kids.back()->is != Is::Block) {
            value(*f.kids.back());
        } else {
            statements(*f.kids.back());
            constant(Value::none());
        }
        emit(oReturn);
        c.locals = static_cast<int>(f.scope->locals.size());
        m_.program.code[static_cast<size_t>(id)] = std::move(c);
        code_ = code, scope_ = scope, line_ = line, path_ = path;
        std::swap(blocks, blocks_);
        emit(oFunc, id, f.op + f.only);
        decorated(f);
    }

    // ---- What has to be undone on the way out of loops and tries
    struct Block {
        enum { Loop, Handler, Finally } kind = Loop;
        bool             pops  = false;  // a 'for': what it goes through is on the stack
        int              again = 0;      // where 'continue' goes
        std::vector<int> ends;           // the jumps of 'break'
        const Node*      body = nullptr;  // of a 'finally'
        std::string      with;            // or what a 'with' has to leave
        bool             async = false;   // (an 'async with')
    };
    void leave(size_t to) {
        std::vector<Block> all = blocks_;
        while (blocks_.size() > to) {
            const Block b = blocks_.back();
            blocks_.pop_back();
            if (b.kind == Block::Loop) continue;
            emit(oEndTry);
            if (b.kind == Block::Finally) last(b);
        }
        // (jumps that were written meanwhile stay with their loops)
        for (size_t i = 0; i < blocks_.size(); ++i) all[i].ends = blocks_[i].ends;
        blocks_ = std::move(all);
    }
    void last(const Block& b) {
        if (b.body) statements(*b.body);
        else {
            load(b.with);
            for (int i = 0; i < 3; ++i) constant(Value::none());
            leaves(b);
            emit(oPop);
        }
    }
    void leaves(const Block& b) {
        emit(oCallAttr, 3, m_.name(b.async ? "__aexit__" : "__exit__"));
        if (b.async) wait();
    }
    // What is on the stack has to come to its end first, and its result is what stays.
    void wait() { emit(oAwait), through(); }
    void through() {  // all that it gives goes on to who has asked for it, and what that one sends goes to it
        constant(Value::none());
        const int again = next(), end = emit(oSend);
        emit(oYield), emit(oJump, again);
        land(end);
    }

    void statements(const Node& b) {
        for (const Ptr& k : b.kids) statement(*k);
    }
    void eachOne(const Node& n) {  // async for
        const std::string of = fresh(), e = fresh();
        value(*n.kids[1]), emit(oCallAttr, 0, m_.name("__aiter__")), store(of);
        Block b;
        b.again     = next();
        const int t = emit(oTry);
        load(of), emit(oCallAttr, 0, m_.name("__anext__")), wait();
        emit(oEndTry);
        storeTo(*n.kids[0]);
        blocks_.push_back(b);
        statements(*n.kids[2]);
        b = blocks_.back();
        blocks_.pop_back();
        line_ = n.line;
        emit(oJump, b.again);
        land(t);
        store(e), load(e), emit(oGlobal, everywhere("StopAsyncIteration")), emit(oMatch), emit(oSwap), emit(oPop);
        const int over = emit(oIfTrue);
        load(e), emit(oRaise);
        land(over);
        if (n.kids[3]) statements(*n.kids[3]);
        for (int j : b.ends) land(j);
    }
    void loop(const Node& n, bool each) {
        if (n.async) return eachOne(n);
        Block b;
        b.pops = each;
        int out = -1;
        if (each) value(*n.kids[1]), emit(oIter);
        b.again = next();
        if (each) {
            out = emit(oNext);
            storeTo(*n.kids[0]);
        } else if (!(n.kids[0]->is == Is::Const && m_.truth(n.kids[0]->value))) {  // (while True: no question to ask)
            out = condition(*n.kids[0], false);
        }
        blocks_.push_back(b);
        statements(*n.kids[each ? 2 : 1]);
        b = blocks_.back();
        blocks_.pop_back();
        line_ = n.line;
        emit(oJump, b.again);
        if (out >= 0) land(out);
        const Ptr& otherwise = n.kids[each ? 3 : 2];
        if (otherwise) statements(*otherwise);
        for (int e : b.ends) land(e);
    }
    void statement(const Node& n) {
        line_ = n.line;
        switch (n.is) {
            case Is::Expr:
                if (n.kids[0]->is == Is::Const) break;  // a text that explains something
                value(*n.kids[0]), emit(oPop);
                break;
            case Is::Assign:
                value(*n.kids.back());
                for (size_t i = 0; i + 1 < n.kids.size(); ++i) {
                    if (i + 2 < n.kids.size()) emit(oDup);
                    storeTo(*n.kids[i]);
                }
                break;
            case Is::Change: {
                const Node& t = *n.kids[0];
                if (t.is == Is::Name) {
                    load(t.text), value(*n.kids[1]);
                    line_ = n.line;
                    emit(oBinary, 0, 0, n.op, 1), store(t.text);
                } else if (t.is == Is::Attr) {
                    value(*t.kids[0]), emit(oDup), emit(oAttr, m_.name(t.text)), value(*n.kids[1]);
                    line_ = n.line;
                    emit(oBinary, 0, 0, n.op, 1), emit(oSwap), emit(oSetAttr, m_.name(t.text));
                } else {
                    value(*t.kids[0]), value(*t.kids[1]), emit(oDup2), emit(oItem), value(*n.kids[1]);
                    line_ = n.line;
                    emit(oBinary, 0, 0, n.op, 1), emit(oRot3), emit(oSetItem);
                }
                break;
            }
            case Is::If: {
                const int no = condition(*n.kids[0], false);
                statements(*n.kids[1]);
                if (n.kids[2]) {
                    const int end = emit(oJump);
                    land(no);
                    statements(*n.kids[2]);
                    land(end);
                } else {
                    land(no);
                }
                break;
            }
            case Is::While: loop(n, false); break;
            case Is::For: loop(n, true); break;
            case Is::Break: case Is::Continue: {
                size_t k = blocks_.size();
                while (k > 0 && blocks_[k - 1].kind != Block::Loop) --k;
                if (k == 0) throw Oops{n.line, std::string("'") + (n.is == Is::Break ? "break" : "continue") + "' can only stand in a loop"};
                leave(k);
                if (n.is == Is::Continue) emit(oJump, blocks_[k - 1].again);
                else {
                    if (blocks_[k - 1].pops) emit(oPop);
                    const int j = emit(oJump);
                    blocks_[k - 1].ends.push_back(j);
                }
                break;
            }
            case Is::Return:
                if (!scope_->outer) throw Oops{n.line, "'return' can only stand in a function"};
                if (n.kids[0]) value(*n.kids[0]);
                else constant(Value::none());
                if (std::any_of(blocks_.begin(), blocks_.end(), [](const Block& b) { return b.kind != Block::Loop; })) {
                    const std::string keep = fresh();
                    store(keep), leave(0), load(keep);
                }
                emit(oReturn);
                break;
            case Is::Pass: case Is::Global: case Is::Nonlocal: break;
            case Is::Def:
                if (inClass()) {
                    std::pair<std::string, std::string> method{classes_.back().variable, n.names.empty() ? "" : n.names[0]};
                    std::swap(method, method_);
                    function(n, classes_.back().name + "." + n.text);
                    std::swap(method, method_);
                } else {
                    function(n, n.text);
                }
                store(n.text);
                break;
            case Is::Class: classOf(n); break;
            case Is::Import:
                // (import a.b.c reads a, a.b and a.b.c, and then the name 'a' stands for the first of them.)
                import(n.names.empty() ? n.text.substr(0, n.text.find('.')) : n.text), store(n.names.empty() ? n.text.substr(0, n.text.find('.')) : n.names[0]);
                for (size_t dot = n.text.find('.'); n.names.empty() && dot != std::string::npos;) {
                    dot = n.text.find('.', dot + 1);
                    import(n.text.substr(0, dot)), emit(oPop);
                }
                break;
            case Is::From:
                texts_ = texts_ || (n.text == "__future__" && std::find(n.names.begin(), n.names.end(), "annotations") != n.names.end());
                import(n.text);
                if (n.names.empty()) emit(oImportAll, m_.name(space_));
                for (size_t i = 0; i < n.names.size(); i += 2) {
                    const std::string whole = n.text + "." + n.names[i];
                    if (bookNamed(whole, m_.language) || packageNamed(whole, m_.language) || !nativeModule(whole, m_.language).empty()) {
                        import(whole);
                    } else {
                        if (m_.ownModule(whole) || m_.ownFolder(whole)) import(whole), emit(oPop);
                        emit(oDup), emit(oAttr, m_.name(n.names[i]), 1);
                    }
                    store(n.names[i + 1]);
                }
                emit(oPop);
                break;
            case Is::Try: tryOf(n); break;
            case Is::With: {
                const std::string of = fresh();
                value(*n.kids[0]), store(of);
                load(of), emit(oCallAttr, 0, m_.name(n.async ? "__aenter__" : "__enter__"));
                if (n.async) wait();
                if (n.kids[1]) storeTo(*n.kids[1]);
                else emit(oPop);
                Block b;
                b.kind = Block::Finally, b.with = of, b.async = n.async;
                guarded(b, [&] { statements(*n.kids[2]); });
                break;
            }
            case Is::Raise:
                if (n.kids[0]) value(*n.kids[0]);
                else if (!caught_.empty()) load(caught_.back());
                emit(oRaise, n.kids[0] || !caught_.empty() ? 0 : 1);
                break;
            case Is::Del:
                for (const Ptr& k : n.kids) {
                    if (k->is == Is::Item) value(*k->kids[0]), value(*k->kids[1]), emit(oDelItem);
                    else if (k->is == Is::Slice) emit(oList, 0), slice(*k), emit(oSetSlice);
                    else if (k->is == Is::Name && inClass() && classes_.back().names.count(k->text)) {
                        emit(oGlobal, everywhere("delattr")), load(classes_.back().variable), constant(m_.str(k->text)), emit(oCall, 2, -1), emit(oPop);
                        classes_.back().names.erase(k->text);
                    } else if (k->is == Is::Name) {
                        const int at = scope_->outer && !scope_->global.count(k->text) ? scope_->slot(k->text) : -1;
                        if (at < 0) emit(oDelGlobal, everywhere(k->text));
                        else emit(oDelGlobal, at, isCell(k->text) ? 2 : 1);
                    } else if (k->is == Is::Attr) {
                        emit(oGlobal, everywhere("delattr")), value(*k->kids[0]), constant(m_.str(k->text)), emit(oCall, 2, -1), emit(oPop);
                    } else throw Oops{n.line, "only names, attributes and elements can be deleted here"};
                }
                break;
            case Is::Assert: {
                const int fine = condition(*n.kids[0], true);
                emit(oGlobal, everywhere("AssertionError"));
                if (n.kids[1]) value(*n.kids[1]);
                emit(oCall, n.kids[1] ? 1 : 0, -1);
                emit(oRaise);
                land(fine);
                break;
            }
            default: break;
        }
    }
    // A body with something that must be done after it in any case.
    template <class Body>
    void guarded(const Block& b, Body body) {
        const int t = emit(oTry);
        blocks_.push_back(b);
        body();
        blocks_.pop_back();
        emit(oEndTry);
        last(b);
        const int end = emit(oJump);
        land(t);
        const std::string e = fresh();
        store(e);
        int over = -1;
        if (b.with.empty()) last(b);
        else {  // __exit__ learns of the exception, and if it gives True, that was the end of it
            load(b.with), load(e), emit(oAttr, m_.name("__class__")), load(e), constant(Value::none());
            leaves(b);
            over = emit(oIfTrue);
        }
        load(e), emit(oRaise);
        land(end);
        if (over >= 0) land(over);
    }
    void tryOf(const Node& n) {
        if (n.kids[2]) {
            Block b;
            b.kind = Block::Finally, b.body = n.kids[2].get();
            return guarded(b, [&] { excepts(n); });
        }
        excepts(n);
    }
    void excepts(const Node& n) {
        if (n.kids.size() == 3) return statements(*n.kids[0]);
        Block b;
        b.kind      = Block::Handler;
        const int t = emit(oTry);
        blocks_.push_back(b);
        statements(*n.kids[0]);
        blocks_.pop_back();
        emit(oEndTry);
        if (n.kids[1]) statements(*n.kids[1]);
        std::vector<int> ends{emit(oJump)};
        land(t);
        const std::string e = fresh();
        store(e);
        caught_.push_back(e);
        bool every = false;
        for (size_t i = 3; i < n.kids.size(); ++i) {
            const Node& x = *n.kids[i];
            line_         = x.line;
            if (every) throw Oops{x.line, "an 'except' without a name must be the last one"};
            int no = -1;
            if (x.kids[0]) {
                load(e), value(*x.kids[0]), emit(oMatch), emit(oSwap), emit(oPop);
                no = emit(oIfFalse);
            } else {
                every = true;
            }
            if (!x.text.empty()) load(e), store(x.text);
            statements(*x.kids[1]);
            ends.push_back(emit(oJump));
            if (no >= 0) land(no);
        }
        if (!every) load(e), emit(oRaise);
        caught_.pop_back();
        for (int k : ends) land(k);
    }
    void classOf(const Node& n) {
        for (const Ptr& k : n.around) value(*k);
        for (const Ptr& k : n.kids[0]->kids) value(*k);
        const std::string of = variables_[&n];
        emit(oClass, m_.name(n.text), static_cast<int>(n.kids[0]->kids.size())), store(of);
        classes_.push_back({of, inClass() ? classes_.back().name + "." + n.text : n.text, scope_, {}});
        if (const Value* const text = explained(*n.kids[1])) constant(*text), store("__doc__");
        if (const std::string path = path_ + classes_.back().name; path != n.text) constant(m_.str(path)), store("__qualname__");
        statements(*n.kids[1]);
        classes_.pop_back();
        const Value hints = hinted(n);
        if (!hints.nothing()) m_.program.consts.push_back(hints);
        load(of), emit(oMade, hints.nothing() ? 0 : static_cast<int>(m_.program.consts.size())), emit(oPop);
        load(of), decorated(n), store(n.text);
    }

    // ---- Values
    // Jumps if the condition is (or is not) true; returns the jump, which has still to be given its goal.
    int condition(const Node& n, bool wanted) {
        if (n.is == Is::Not) return condition(*n.kids[0], !wanted);
        value(n);
        return emit(wanted ? oIfTrue : oIfFalse);
    }
    void joined(const Node& n) {
        if (n.kids.empty()) return constant(m_.str(""));
        for (const Ptr& k : n.kids) value(*k);
        if (n.kids.size() > 1 || n.kids[0]->is != Is::Shown) emit(oJoin, static_cast<int>(n.kids.size()));
    }
    void value(const Node& n) {
        const int was = line_;
        line_         = n.line;
        switch (n.is) {
            case Is::Const: constant(n.value); break;
            case Is::Name: load(n.text); break;
            case Is::Attr:
                if (isSuper(*n.kids[0])) {
                    if (n.kids[0]->kids.size() == 3) value(*n.kids[0]->kids[1]), value(*n.kids[0]->kids[2]);
                    else load(method_.first), load(method_.second);
                    emit(oSuper, m_.name(n.text));
                }
                else value(*n.kids[0]), emit(oAttr, m_.name(n.text));
                break;
            case Is::Item: value(*n.kids[0]), value(*n.kids[1]), emit(oItem); break;
            case Is::Slice: slice(n), emit(oSlice); break;
            case Is::Cut:  // a from:to:step beside others
                for (const Ptr& k : n.kids)
                    if (k) value(*k);
                    else constant(Value::none());
                emit(oTuple, 3, 0, 1);
                break;
            case Is::Call: call(n); break;
            case Is::Binary: value(*n.kids[0]), value(*n.kids[1]), line_ = n.line, emit(oBinary, 0, 0, n.op); break;
            case Is::Compare: {
                value(*n.kids[0]);
                std::vector<int> ends;
                for (size_t i = 0; i < n.ops.size(); ++i) {
                    value(*n.kids[i + 1]);
                    const bool more = i + 1 < n.ops.size();
                    if (more) emit(oDup), emit(oRot3);
                    const int op = n.ops[i];
                    if (op >= kIn) emit(op == kIn ? oIn : op == kNotIn ? oNotIn : op == kIs ? oIs : oIsNot);
                    else emit(oCompare, 0, 0, op);
                    if (more) ends.push_back(emit(oIfFalseKeep));
                }
                if (ends.empty()) break;
                const int end = emit(oJump);
                for (int e : ends) land(e);
                emit(oSwap), emit(oPop);
                land(end);
                break;
            }
            case Is::And: case Is::Or: {
                value(*n.kids[0]);
                const int j = emit(n.is == Is::And ? oIfFalseKeep : oIfTrueKeep);
                value(*n.kids[1]);
                land(j);
                break;
            }
            case Is::Not: value(*n.kids[0]), emit(oNot); break;
            case Is::Minus: value(*n.kids[0]), emit(oNegate); break;
            case Is::Plus: value(*n.kids[0]), emit(oPlus); break;
            case Is::Invert: value(*n.kids[0]), emit(oInvert); break;
            case Is::IfElse: {
                const int no = condition(*n.kids[0], false);
                value(*n.kids[1]);
                const int end = emit(oJump);
                land(no);
                value(*n.kids[2]);
                land(end);
                break;
            }
            case Is::List: case Is::Tuple:
                if (n.op) {
                    if (n.is == Is::Tuple) emit(oGlobal, everywhere("tuple"));
                    spread(n, 0, n.kids.size());
                    if (n.is == Is::Tuple) emit(oCall, 1, -1);
                    break;
                }
                for (const Ptr& k : n.kids) value(*k);
                emit(n.is == Is::List ? oList : oTuple, static_cast<int>(n.kids.size()));
                break;
            case Is::Dict:
                if (n.op) {  // {**a, "b": c}
                    emit(oDict, 0);
                    for (size_t i = 0; i < n.kids.size(); i += 2) {
                        if (n.kids[i]) value(*n.kids[i]), value(*n.kids[i + 1]), emit(oAppend, 2, 0, 1);
                        else value(*n.kids[i + 1]), emit(oMerge);
                    }
                    break;
                }
                for (const Ptr& k : n.kids) value(*k);
                emit(oDict, static_cast<int>(n.kids.size() / 2));
                break;
            case Is::Set:
                if (n.op == 1) spread(n, 0, n.kids.size());
                else for (const Ptr& k : n.kids) value(*k);
                emit(oSet, n.op ? -1 : static_cast<int>(n.kids.size()));
                break;
            case Is::ListOf: case Is::DictOf: {
                emit(n.is == Is::ListOf ? oList : oDict, 0);
                clause(n, n.is == Is::ListOf ? 1 : 2);
                break;
            }
            case Is::Lambda: function(n, n.text.empty() ? "<lambda>" : n.text); break;
            case Is::Yield:
                if (n.kids[0]) value(*n.kids[0]);
                else constant(Value::none());
                if (n.op) emit(oIter), through();
                else emit(oYield);
                break;
            case Is::Await: value(*n.kids[0]), line_ = n.line, wait(); break;
            case Is::Joined: joined(n); break;
            case Is::Shown:
                value(*n.kids[0]);
                if (n.kids[1]) joined(*n.kids[1]);
                else constant(m_.str(""));
                emit(oFormat, 0, 0, n.op);
                break;
            case Is::Walrus: value(*n.kids[0]), emit(oDup), store(n.text); break;
            default: break;
        }
        line_ = was;
    }
    void clause(const Node& n, size_t k) {
        const size_t first = n.is == Is::ListOf ? 1 : 2;
        if (k == n.kids.size()) {
            for (size_t i = 0; i < first; ++i) value(*n.kids[i]);
            emit(oAppend, static_cast<int>(k), 0, n.is == Is::DictOf ? 1 : 0);
            return;
        }
        const Node& c = *n.kids[k];
        value(*c.kids[1]), emit(oIter);
        const int again = next(), out = emit(oNext);
        storeTo(*c.kids[0]);
        std::vector<int> no;
        for (size_t i = 2; i < c.kids.size(); ++i) no.push_back(condition(*c.kids[i], false));
        clause(n, k + 1);
        for (int j : no) code_->ins[static_cast<size_t>(j)].a = again;
        emit(oJump, again);
        land(out);
    }
    // super() in a method: its class and its first parameter are known here. Or, as it was written once: super(Class, self).
    bool isSuper(const Node& n) const { return n.is == Is::Call && ((n.kids.size() == 1 && !method_.first.empty()) || n.kids.size() == 3) && n.kids[0]->is == Is::Name && n.kids[0]->text == "super"; }
    // A list of these, with all that is in those with a star.
    void spread(const Node& n, size_t from, size_t to) {
        int single = 0;
        bool begun = false;
        auto flush = [&] {
            if (begun && !single) return;
            emit(oList, single);
            if (begun) emit(oBinary, 0, 0, kAdd, 1);
            begun = true, single = 0;
        };
        for (size_t i = from; i < to; ++i) {
            const Node& k = *n.kids[i];
            if (k.is != Is::Spread) {
                value(k), ++single;
                continue;
            }
            flush();
            value(*k.kids[0]);
            line_ = k.line;
            emit(oBinary, 0, 0, kAdd, 2);  // (2: what is in it, even if it has an __radd__)
        }
        flush();
    }
    void call(const Node& n) {
        const int named = static_cast<int>(n.names.size()), plain = static_cast<int>(n.kids.size()) - 1 - named;
        const Node& f = *n.kids[0];
        int keywords = -1;
        if (named) {
            std::vector<int> ids;
            for (const std::string& s : n.names) ids.push_back(m_.name(s));
            m_.program.keywords.push_back(ids);
            keywords = static_cast<int>(m_.program.keywords.size()) - 1;
        }
        if (n.op || !n.around.empty()) {  // f(a, *more, **named)
            value(f);
            spread(n, 1, static_cast<size_t>(plain) + 1);
            for (size_t i = static_cast<size_t>(plain) + 1; i < n.kids.size(); ++i) value(*n.kids[i]);
            for (const Ptr& k : n.around) value(*k);
            line_ = n.line;
            emit(oCallList, static_cast<int>(n.around.size()), keywords);
            return;
        }
        const bool method = f.is == Is::Attr && !isSuper(*f.kids[0]);
        value(method ? *f.kids[0] : f);
        for (size_t i = 1; i < n.kids.size(); ++i) value(*n.kids[i]);
        line_ = n.line;
        if (method) emit(oCallAttr, plain, m_.name(f.text), 0, keywords + 1);
        else emit(oCall, plain, keywords);
    }

    struct InClass {
        std::string           variable, name;
        Scope*                scope;
        std::set<std::string> names;
    };
    Machine&                            m_;
    int&                                hidden_;
    std::string                         space_;             // the library that this is the text of
    bool                                texts_ = false;     // what is said of the types stays as it is written
    bool                                own_;               // it is a file of the program's own
    std::vector<std::unique_ptr<Scope>> scopes_;
    Code*                               code_  = nullptr;
    Scope*                              scope_ = nullptr;
    int                                 line_  = 1;
    bool                                gives_ = false;     // it has a function with a 'yield' or an 'await'
    std::vector<Block>                  blocks_;
    std::vector<std::string>            caught_;
    std::vector<InClass>                classes_;
    std::map<const Node*, std::string>  variables_;         // of a class: where it is kept for its own methods
    std::string                         path_;              // what stands before the name of a function in another one: "outer.<locals>."
    std::string                         within_;            // the variable of the class whose own names are being looked at; "": of none
    std::pair<std::string, std::string> around_;            // of the method that is being looked at: that of its class, and its first parameter
    std::pair<std::string, std::string> method_;  // the class that the present method belongs to, and its first parameter
};

}  // namespace

// The libraries that a text wants, and those that they want themselves.
static bool compileOwn(const std::string& name, const std::string& text, Machine& m, ScriptError& error);
static bool fetch(const std::vector<std::string>& wanted, Machine& m, ScriptError& error) {
    for (const std::string& w : wanted)
        for (size_t dot = w.find('.');; dot = w.find('.', dot + 1)) {  // (a.b.c: a, a.b, a.b.c)
            const std::string  name = w.substr(0, dot);
            const std::string* own  = m.ownModule(name);
            if (own && !compileOwn(name, *own, m, error)) return false;
            for (const Book* b : {own ? nullptr : bookNamed(name, m.language), own ? nullptr : halfOf(name, m.language)})
                if (b && !compileBook(*b, m, error)) return false;
            if (dot == std::string::npos) break;
        }
    return true;
}
bool compileBook(const Book& b, Machine& m, ScriptError& error) {
    const int id = m.name(b.name);
    if (m.books.count(id)) return true;
    m.books[id];
    try {
        int    hidden = 0;
        Ptr    all    = Parser(words(b.text, 1, false), m, hidden).program();
        Writer w(m, hidden, b.name);
        m.books[id].code = w.program(*all);
        return fetch(w.imports, m, error);
    } catch (const Oops& o) {
        error = {1, std::string("in the library ") + b.name + ", line " + std::to_string(o.line) + ": " + o.text};
        return false;
    }
}
// A file beside the program, as a module of its own.
static bool compileOwn(const std::string& name, const std::string& text, Machine& m, ScriptError& error) {
    const int id = m.name(name);
    if (m.books.count(id)) return true;
    m.books[id];
    std::string file;
    m.ownModule(name, &file);
    const int first = m.source(file);
    try {
        int    hidden = 0;
        Ptr    all    = Parser(words(text, first + 1, false), m, hidden).program();
        Writer w(m, hidden, name, true);
        m.books[id].code = w.program(*all);
        return fetch(w.imports, m, error);
    } catch (const Oops& o) {
        return error = m.told(o.line, o.text), false;
    }
}
int compileImport(const std::string& name, Machine& m, ScriptError& error) {
    if (!fetch({name}, m, error)) return -1;
    Code c;
    c.name  = "import";
    c.ins   = {{oImport, 0, 0, m.name(name), 0}, {oReturn, 0, 0, 0, 0}};
    if (const Book* b = halfOf(name, m.language)) c.ins.insert(c.ins.begin(), {{oImport, 0, 0, m.name(b->name), 0}, {oPop, 0, 0, 0, 0}});
    c.lines.assign(c.ins.size(), 0);
    m.program.code.push_back(std::move(c));
    return static_cast<int>(m.program.code.size()) - 1;
}
int compileAsk(const std::string& module, const std::string& function, int with, Machine& m, ScriptError& error) {
    if (!fetch({module}, m, error)) return -1;
    Code c;
    c.name = function, c.params = c.locals = 1, c.paramNames = {m.name("with")};
    c.ins.push_back({oImport, 0, 0, m.name(module), 0});
    for (int k = 0; k < with; ++k) {
        m.program.consts.push_back(Value::of(static_cast<long long>(k)));
        c.ins.insert(c.ins.end(), {{oLocal, 0, 0, 0, 0}, {oConst, 0, 0, static_cast<int>(m.program.consts.size()) - 1, 0}, {oItem, 0, 0, 0, 0}});
    }
    c.ins.insert(c.ins.end(), {{oCallAttr, 0, 0, with, m.name(function)}, {oReturn, 0, 0, 0, 0}});
    c.lines.assign(c.ins.size(), 0);
    m.program.code.push_back(std::move(c));
    return static_cast<int>(m.program.code.size()) - 1;
}
int compileMore(const std::string& text, bool value, Machine& m, ScriptError& error, const std::string& space) {
    const int first = m.source("<string>");
    try {
        int        hidden = 1000 * static_cast<int>(m.sources.size());  // (names that the program itself does not have)
        Parser     p(words(text, first + 1, value), m, hidden);
        Ptr        all = value ? p.alone() : p.program();
        Writer     w(m, hidden, space, !space.empty() && m.ownModule(space));
        const int  code = w.program(*all, value);
        return fetch(w.imports, m, error) ? code : -1;
    } catch (const Oops& o) {
        error = {o.line - first, o.text + (value ? "" : " (line " + std::to_string(o.line - first) + " of the text)")};
        return -1;
    }
}
// (Line by line: the program may be for another Python, and need not be right in all of its lines.)
std::vector<std::string> importsOf(const std::string& program) {
    std::vector<std::string> all;
    const auto inName = [](char c) { return c == '_' || c == '.' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<unsigned char>(c) >= 128; };
    for (size_t at = 0; at < program.size();) {
        const size_t end = std::min(program.find('\n', at), program.size());
        size_t       k   = program.find_first_not_of(" \t", at);
        at               = end + 1;
        if (k >= end) continue;
        const bool from = program.compare(k, 5, "from ") == 0;
        if (!from && program.compare(k, 7, "import ") != 0) continue;
        for (k += from ? 5 : 7; k < end;) {
            k = std::min(program.find_first_not_of(" \t", k), end);
            const size_t begins = k;
            while (k < end && inName(program[k])) ++k;
            if (k == begins) break;
            if (program[begins] != '.') all.push_back(program.substr(begins, k - begins));  // (else it is one of its own folder)
            k = std::min(program.find_first_of(",;#", k), end);
            if (from || k == end || program[k] != ',') break;
            ++k;
        }
    }
    return all;
}
bool compilePython(const std::string& text, Machine& m, ScriptError& error) {
    try {
        int    hidden = 0;
        Ptr    all    = Parser(words(text, 1, false), m, hidden).program();
        Writer w(m, hidden);
        w.program(*all);
        return fetch(w.imports, m, error);
    } catch (const Oops& o) {
        error = {o.line, o.text};
        return false;
    }
}

}  // namespace ckt
