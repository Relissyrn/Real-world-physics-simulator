// app/lab_text.hpp - a text being written: one line of it (a name, a value), or a whole program.
#pragma once
#include <string>
#include <vector>

namespace dpapp {

class TextEdit {
public:
    struct At {  // before the character 'col' of the line
        int  line = 0, col = 0;
        bool operator==(const At& o) const { return line == o.line && col == o.col; }
        bool operator!=(const At& o) const { return !(*this == o); }
        bool operator<(const At& o) const { return line != o.line ? line < o.line : col < o.col; }
    };

    explicit TextEdit(bool oneLine = false) : one_(oneLine) {}

    void                             set(const std::wstring& text);  // another text: the caret at its start, nothing to undo
    std::wstring                     text() const;                   // the lines, with \n between them
    const std::vector<std::wstring>& lines() const { return lines_; }
    unsigned                         version() const { return version_; }  // changes with the text

    At           caret() const { return caret_; }
    At           from() const { return caret_ < anchor_ ? caret_ : anchor_; }  // the selection
    At           to() const { return caret_ < anchor_ ? anchor_ : caret_; }
    bool         chosen() const { return caret_ != anchor_; }
    std::wstring selection() const;
    void         go(At at, bool keep = false);  // keep: what is between stays selected
    void         all();
    void         word(At at);
    void         row(int line);

    bool put(const std::wstring& text);                                // in the place of the selection; false: it would get too long
    void type(wchar_t c);                                              // as WM_CHAR brings it
    bool key(unsigned key, bool shift, bool ctrl, int page);           // as WM_KEYDOWN does; false: it means nothing here
    void comment(const std::wstring& mark);                            // the selected lines become comments, or text again
    bool undo() { return back(undo_, redo_); }
    bool redo() { return back(redo_, undo_); }

private:
    struct Kept {
        std::vector<std::wstring> lines;
        At                        caret, anchor;
    };
    void keep(bool goesOn = false);  // for undo; goesOn: typing on belongs to the change before
    bool back(std::vector<Kept>& from, std::vector<Kept>& to);
    At   hold(At at) const;          // within the text
    At   left(At at, bool word) const;
    At   right(At at, bool word) const;
    void cut();                      // the selection
    void indent(bool out);
    int  width(int line) const { return static_cast<int>(lines_[static_cast<size_t>(line)].size()); }
    size_t size() const;             // characters

    std::vector<std::wstring> lines_ = {std::wstring()};
    At                        caret_, anchor_;
    int                       wish_ = -1;  // the column that Up and Down try to keep
    bool                      one_;
    bool                      typing_ = false;
    unsigned                  version_ = 1;
    std::vector<Kept>         undo_, redo_;
};

}  // namespace dpapp
