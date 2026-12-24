// app/lab_text.cpp - a text being written: moving about in it, changing it, taking changes back.
#include "common.hpp"
#include "lab_text.hpp"

namespace dpapp {

namespace {

constexpr int    kTab      = 4;    // spaces
constexpr size_t kUndoMost = 200;
constexpr size_t kLongest = 200000, kLongestLine = 4000;  // characters of a program (more a computer does not take), and of a single line

int kindOfChar(wchar_t c) { return c == L' ' || c == L'\t' ? 0 : iswalnum(c) || c == L'_' ? 1 : 2; }

int spacesBefore(const std::wstring& s) {
    size_t n = 0;
    while (n < s.size() && s[n] == L' ') ++n;
    return static_cast<int>(n);
}

}  // namespace

void TextEdit::set(const std::wstring& text) {
    lines_.assign(1, std::wstring());
    for (wchar_t c : text) {
        if (c == L'\n' && !one_) lines_.emplace_back();
        else if (c == L'\t') lines_.back() += one_ ? L" " : std::wstring(static_cast<size_t>(kTab), L' ');
        else if (c != L'\r') lines_.back() += c == L'\n' ? L' ' : c;
    }
    caret_ = anchor_ = At{};
    wish_   = -1;
    typing_ = false;
    undo_.clear(), redo_.clear();
    ++version_;
}

std::wstring TextEdit::text() const {
    std::wstring t = lines_[0];
    for (size_t i = 1; i < lines_.size(); ++i) t += L'\n' + lines_[i];
    return t;
}

TextEdit::At TextEdit::hold(At at) const {
    at.line = std::clamp(at.line, 0, static_cast<int>(lines_.size()) - 1);
    at.col  = std::clamp(at.col, 0, width(at.line));
    return at;
}

std::wstring TextEdit::selection() const {
    const At a = from(), b = to();
    if (a.line == b.line) return lines_[static_cast<size_t>(a.line)].substr(static_cast<size_t>(a.col), static_cast<size_t>(b.col - a.col));
    std::wstring t = lines_[static_cast<size_t>(a.line)].substr(static_cast<size_t>(a.col));
    for (int i = a.line + 1; i < b.line; ++i) t += L'\n' + lines_[static_cast<size_t>(i)];
    return t + L'\n' + lines_[static_cast<size_t>(b.line)].substr(0, static_cast<size_t>(b.col));
}

void TextEdit::go(At at, bool keepIt) {
    caret_ = hold(at);
    if (!keepIt) anchor_ = caret_;
    wish_   = -1;
    typing_ = false;
}

void TextEdit::all() {
    anchor_ = At{};
    caret_  = At{static_cast<int>(lines_.size()) - 1, width(static_cast<int>(lines_.size()) - 1)};
    typing_ = false;
}

void TextEdit::word(At at) {
    at                    = hold(at);
    const std::wstring& s = lines_[static_cast<size_t>(at.line)];
    if (s.empty()) return go(at);
    const int kind = kindOfChar(s[static_cast<size_t>(std::min(at.col, width(at.line) - 1))]);
    int       a = std::min(at.col, width(at.line) - 1), b = a;
    while (a > 0 && kindOfChar(s[static_cast<size_t>(a - 1)]) == kind) --a;
    while (b < width(at.line) && kindOfChar(s[static_cast<size_t>(b)]) == kind) ++b;
    go({at.line, a}), go({at.line, b}, true);
}

void TextEdit::row(int line) {
    go({line, 0});
    if (line + 1 < static_cast<int>(lines_.size())) go({line + 1, 0}, true);
    else go({line, 1 << 30}, true);
}

void TextEdit::keep(bool goesOn) {
    if (!(goesOn && typing_)) {
        undo_.push_back({lines_, caret_, anchor_});
        if (undo_.size() > kUndoMost) undo_.erase(undo_.begin());
    }
    redo_.clear();
    typing_ = goesOn;
    wish_   = -1;
    ++version_;
}

bool TextEdit::back(std::vector<Kept>& out, std::vector<Kept>& in) {
    if (out.empty()) return false;
    in.push_back({lines_, caret_, anchor_});
    lines_ = std::move(out.back().lines), caret_ = out.back().caret, anchor_ = out.back().anchor;
    out.pop_back();
    typing_ = false;
    wish_   = -1;
    ++version_;
    return true;
}

void TextEdit::cut() {
    const At a = from(), b = to();
    std::wstring rest = lines_[static_cast<size_t>(b.line)].substr(static_cast<size_t>(b.col));
    lines_[static_cast<size_t>(a.line)].resize(static_cast<size_t>(a.col));
    lines_[static_cast<size_t>(a.line)] += rest;
    lines_.erase(lines_.begin() + a.line + 1, lines_.begin() + b.line + 1);
    caret_ = anchor_ = a;
}

size_t TextEdit::size() const {
    size_t n = lines_.size() - 1;
    for (const std::wstring& l : lines_) n += l.size();
    return n;
}

bool TextEdit::put(const std::wstring& text) {
    if (!text.empty() && size() + text.size() > (one_ ? kLongestLine : kLongest)) return false;
    keep();
    cut();
    TextEdit piece(one_);
    piece.set(text);
    std::wstring&      here = lines_[static_cast<size_t>(caret_.line)];
    const std::wstring rest = here.substr(static_cast<size_t>(caret_.col));
    here.resize(static_cast<size_t>(caret_.col));
    here += piece.lines_[0];
    lines_.insert(lines_.begin() + caret_.line + 1, piece.lines_.begin() + 1, piece.lines_.end());
    caret_.line += static_cast<int>(piece.lines_.size()) - 1;
    caret_.col = width(caret_.line);
    lines_[static_cast<size_t>(caret_.line)] += rest;
    anchor_ = caret_;
    return true;
}

void TextEdit::type(wchar_t c) {
    if (c == L'\r' && one_) return;
    if (c == L'\r') {  // the next line begins where this one does; deeper after a ':' or a '{'
        const std::wstring before = lines_[static_cast<size_t>(from().line)].substr(0, static_cast<size_t>(from().col));
        int                in     = spacesBefore(before);
        const size_t       last   = before.find_last_not_of(L' ');
        if (last != std::wstring::npos && (before[last] == L':' || before[last] == L'{')) in += kTab;
        put(L'\n' + std::wstring(static_cast<size_t>(in), L' '));
        return;
    }
    if (c == L'\t') {
        if (one_) return;
        if (from().line != to().line) return indent(false);
        put(std::wstring(static_cast<size_t>(kTab - from().col % kTab), L' '));
        return;
    }
    if (c < 32 || c == 127) return;
    const std::wstring& line = lines_[static_cast<size_t>(caret_.line)];
    if (c == L'}' && !chosen() && caret_.col >= kTab && spacesBefore(line) >= caret_.col) {  // closes what the lines before are in
        keep();
        lines_[static_cast<size_t>(caret_.line)].erase(0, static_cast<size_t>(kTab));
        caret_.col -= kTab;
        anchor_ = caret_;
        lines_[static_cast<size_t>(caret_.line)].insert(static_cast<size_t>(caret_.col), 1, c);
        ++caret_.col, anchor_ = caret_;
        return;
    }
    keep(!chosen() && c != L' ');  // (a step back takes a word away)
    cut();
    lines_[static_cast<size_t>(caret_.line)].insert(static_cast<size_t>(caret_.col), 1, c);
    ++caret_.col;
    anchor_ = caret_;
}

TextEdit::At TextEdit::left(At at, bool word) const {
    if (at.col == 0) return at.line == 0 ? at : At{at.line - 1, width(at.line - 1)};
    const std::wstring& s = lines_[static_cast<size_t>(at.line)];
    if (!word) return {at.line, at.col - (at.col > 1 && IS_LOW_SURROGATE(s[static_cast<size_t>(at.col - 1)]) ? 2 : 1)};
    while (at.col > 0 && kindOfChar(s[static_cast<size_t>(at.col - 1)]) == 0) --at.col;
    if (at.col == 0) return at;
    for (const int kind = kindOfChar(s[static_cast<size_t>(at.col - 1)]); at.col > 0 && kindOfChar(s[static_cast<size_t>(at.col - 1)]) == kind;) --at.col;
    return at;
}

TextEdit::At TextEdit::right(At at, bool word) const {
    const int w = width(at.line);
    if (at.col >= w) return at.line + 1 >= static_cast<int>(lines_.size()) ? at : At{at.line + 1, 0};
    const std::wstring& s = lines_[static_cast<size_t>(at.line)];
    if (!word) return {at.line, at.col + (at.col + 1 < w && IS_HIGH_SURROGATE(s[static_cast<size_t>(at.col)]) ? 2 : 1)};
    for (const int kind = kindOfChar(s[static_cast<size_t>(at.col)]); at.col < w && kindOfChar(s[static_cast<size_t>(at.col)]) == kind;) ++at.col;
    while (at.col < w && kindOfChar(s[static_cast<size_t>(at.col)]) == 0) ++at.col;
    return at;
}

void TextEdit::indent(bool out) {
    const int a = from().line, b = to().line - (to().line > from().line && to().col == 0 ? 1 : 0);
    keep();
    for (int i = a; i <= b; ++i) {
        std::wstring& s = lines_[static_cast<size_t>(i)];
        if (out) s.erase(0, static_cast<size_t>(std::min(kTab, spacesBefore(s))));
        else if (!s.empty()) s.insert(0, static_cast<size_t>(kTab), L' ');
    }
    anchor_ = {a, 0};
    caret_  = {b, width(b)};
}

void TextEdit::comment(const std::wstring& mark) {
    const int a = from().line, b = to().line - (to().line > from().line && to().col == 0 ? 1 : 0);
    bool      all = true;
    int       in  = 1 << 30;
    for (int i = a; i <= b; ++i) {
        const std::wstring& s = lines_[static_cast<size_t>(i)];
        const int           n = spacesBefore(s);
        if (n == static_cast<int>(s.size())) continue;
        in = std::min(in, n);
        if (s.compare(static_cast<size_t>(n), mark.size(), mark) != 0) all = false;
    }
    if (in == 1 << 30) return;
    keep();
    for (int i = a; i <= b; ++i) {
        std::wstring& s = lines_[static_cast<size_t>(i)];
        const size_t  n = static_cast<size_t>(spacesBefore(s));
        if (n == s.size()) continue;
        if (!all) s.insert(static_cast<size_t>(in), mark + L" ");
        else s.erase(n, mark.size() + (n + mark.size() < s.size() && s[n + mark.size()] == L' ' ? 1 : 0));
    }
    caret_ = hold(caret_), anchor_ = hold(anchor_);
}

bool TextEdit::key(unsigned key, bool shift, bool ctrl, int page) {
    At at = caret_;
    switch (key) {
    case VK_LEFT:
        at = !shift && !ctrl && chosen() ? from() : left(at, ctrl);
        break;
    case VK_RIGHT:
        at = !shift && !ctrl && chosen() ? to() : right(at, ctrl);
        break;
    case VK_HOME: {
        if (ctrl) at.line = 0;
        const int in = ctrl ? 0 : spacesBefore(lines_[static_cast<size_t>(at.line)]);
        at.col       = at.col == in ? 0 : in;  // the first word, then the edge
        break;
    }
    case VK_END:
        if (ctrl) at.line = static_cast<int>(lines_.size()) - 1;
        at.col = width(at.line);
        break;
    case VK_UP:
    case VK_DOWN:
    case VK_PRIOR:
    case VK_NEXT: {
        if (one_) return false;
        const int wish = wish_ >= 0 ? wish_ : caret_.col;
        const int by   = key == VK_UP ? -1 : key == VK_DOWN ? 1 : key == VK_PRIOR ? -page : page;
        if (at.line + by < 0) at = At{};
        else if (at.line + by >= static_cast<int>(lines_.size())) at = At{static_cast<int>(lines_.size()) - 1, 1 << 30};
        else at = At{at.line + by, wish};
        go(at, shift);
        wish_ = wish;
        return true;
    }
    case VK_BACK:
    case VK_DELETE: {
        if (!chosen()) {
            const int in = spacesBefore(lines_[static_cast<size_t>(at.line)]);
            if (key == VK_DELETE) at = right(at, ctrl);
            else if (!one_ && !ctrl && at.col > 0 && at.col <= in) at.col = (at.col - 1) / kTab * kTab;  // one step out
            else at = left(at, ctrl);
            if (at == caret_) return true;
            keep(true);
            anchor_ = at;
        } else {
            keep();
        }
        cut();
        return true;
    }
    case VK_TAB:
        if (one_ || !shift) return false;
        indent(true);
        return true;
    default: return false;
    }
    go(at, shift);
    return true;
}

}  // namespace dpapp
