// =============================================================================
//  circuit/books_tools.cpp  -  the Linux of a Raspberry Pi: its commands
// =============================================================================
//  The commands that a Raspberry Pi has besides its shell (books_linux.cpp). Each
//  book is read when one of its commands is used for the first time.
//
//    _toolt   text: cat, grep, sort, cut, tr, head, tail, wc, date, ...
//    _toolf   files: ls, cp, mv, rm, mkdir, chmod, find, du, df, diff, ...
//    _tooly   the system: ps, top, free, uname, id, env, kill by name, ...
//    _tools   services: systemctl, journalctl, crontab, shutdown, reboot
//    _toolp   the board: pinctrl, gpioget, gpioset, i2cdetect, vcgencmd, ...
//    _tooln   the network: ping, ip, nmcli, ss, nc, ...
//    _toolw   the web: curl, wget
//    _toola   awk
//    _toole   sed
//
//  What they write is what the commands of Raspberry Pi OS (Debian 13) write,
//  as far as the lab has what they ask about.
// =============================================================================
#include "machine.hpp"

#include <algorithm>

namespace ckt {
namespace {

constexpr int kPi = Book::Pi;

const std::vector<Book> kBooks = {
    {"_toolt", kPi, R"py(
import os, re, time, _core, _linux
import _bashx
from _bashx import Failed, options, feed, whole, why, quote, worded
# Commands that work on text, line by line. Each gives out its lines as they are ready, so that a pipe can be endless.
def _tool(fn):  # what a command says of its own mistakes comes out in the usual form
    def run(sh, argv, io):
        try:
            status = yield from fn(sh, argv, io)
        except Failed as e:
            io.err(e.text + "\n")
            status = e.status
        return status or 0
    return run
def _seen(l, tabs, marks):  # cat -T and -v: a tab as ^I; what cannot be seen as ^A, and a byte above 127 as M- and what is left of it
    out = ""
    for c in l:
        n = ord(c)
        if c == "\n" or 32 <= n < 127 or (c == "\t" and not tabs) or (c != "\t" and not marks):
            out += c
        elif c == "\t":
            out += "^I"
        else:
            for b in c.encode():
                out += "M-" if b > 127 else ""
                b &= 127
                out += "^" + chr(b + 64) if b < 32 else "^?" if b == 127 else chr(b)
    return out
def t_cat(sh, argv, io):
    o, files = options("cat", argv[1:], "nbAEsTuvet", "", {"--number": "n", "--show-all": "A", "--number-nonblank": "b", "--show-ends": "E", "--squeeze-blank": "s",
                                                           "--show-tabs": "T", "--show-nonprinting": "v"})
    ends, tabs, marks = [k for k in "AEe" if k in o], [k for k in "ATt" if k in o], [k for k in "Avet" if k in o]
    bad, n, empty = [0], 0, False
    for l in feed(sh, io, "cat", files, bad):
        if "s" in o and l == "\n" and empty:
            continue  # (of several empty lines one is left)
        empty = l == "\n"
        if tabs or marks:
            l = _seen(l, tabs, marks)
        if ends and l.endswith("\n"):
            l = l[:-1] + "$\n"
        if ("n" in o and "b" not in o) or ("b" in o and l not in ("\n", "$\n")):
            n += 1
            l = "%6d\t%s" % (n, l)
        yield l
    return 1 if bad[0] else 0
def t_tac(sh, argv, io):
    bad = [0]
    rows = list(feed(sh, io, "tac", argv[1:], bad))
    for l in reversed(rows):
        yield l if l.endswith("\n") else l + "\n"
    return 1 if bad[0] else 0
def _count(name, args):  # head -5, tail -n 5, tail -n +3: (the number, counted from the front?, the other words)
    n, front, rest, i = 10, False, [], 0
    while i < len(args):
        a = args[i]
        if re.fullmatch(r"-\d+", a):
            n = int(a[1:])
        elif a in ("-n", "--lines", "-c", "--bytes") or a.startswith("-n") or a.startswith("--lines=") or a.startswith("--bytes=") or re.fullmatch(r"-c[-+]?\d+", a):
            if a.startswith("-c") or a.startswith("--bytes"):
                rest.append("-c")  # (bytes, not lines)
            v = a[2:] if (a.startswith("-n") or a.startswith("-c")) and len(a) > 2 else a.split("=", 1)[1] if "=" in a else None
            if v is None:
                i += 1
                if i >= len(args):
                    raise Failed("%s: option requires an argument -- 'n'\nTry '%s --help' for more information." % (name, name), 1)
                v = args[i]
            front = v.startswith("+") or (name == "head" and v.startswith("-"))
            n = whole(name, v.lstrip("+-"), "invalid number of lines")
        elif a in ("-q", "-v", "-f", "-F", "--follow", "--quiet", "--silent", "--retry") or re.fullmatch(r"-s\d*|--sleep-interval=.*|--pid=.*", a):
            rest.append(a)
        elif a.startswith("-") and len(a) > 1:
            raise Failed("%s: invalid option -- '%s'\nTry '%s --help' for more information." % (name, a[1:2], name), 1)
        else:
            rest.append(a)
        i += 1
    return n, front, rest
def t_head(sh, argv, io):
    n, but, rest = _count("head", argv[1:])
    files = [a for a in rest if not a.startswith("-") or a == "-"]
    status = 0
    for k, f in enumerate(files or ["-"]):
        bad = [0]
        if len(files) > 1 and "-q" not in rest:
            yield ("\n" if k else "") + "==> %s <==\n" % ("standard input" if f == "-" else f)
        if "-c" in rest:
            text = "".join(list(feed(sh, io, "head", [f], bad)))
            yield text[:max(0, len(text) - n)] if but else text[:n]
        elif but:  # all but the last n
            rows = list(feed(sh, io, "head", [f], bad))
            for l in rows[:max(0, len(rows) - n)]:
                yield l
        else:
            got = 0
            if n > 0:
                for l in feed(sh, io, "head", [f], bad):
                    yield l
                    got += 1
                    if got >= n:
                        break
        status = 1 if bad[0] else status
    return status
def t_tail(sh, argv, io):
    n, plus, rest = _count("tail", argv[1:])
    files = [a for a in rest if not a.startswith("-") or a == "-"]
    follow = [a for a in rest if a in ("-f", "-F", "--follow")]
    status, seen = 0, {}
    for k, f in enumerate(files or ["-"]):
        bad = [0]
        if len(files) > 1 and "-q" not in rest:
            yield ("\n" if k else "") + "==> %s <==\n" % ("standard input" if f == "-" else f)
        rows = list(feed(sh, io, "tail", [f], bad))
        if "-c" in rest:
            text = "".join(rows)
            rows, text = [], (text[n - 1 if n else 0:] if plus else text[max(0, len(text) - n):] if n else "")
            yield text
        for l in (rows[n - 1 if n else 0:] if plus else rows[max(0, len(rows) - n):] if n else []):
            yield l
        status = 1 if bad[0] else status
        seen[f] = sum([len(l) for l in rows])
    if follow and files:  # it goes on to show what is added, until somebody stops it
        if "-F" not in rest:  # (-F also waits for a file that is not there yet)
            files = [f for f in files if f == "-" or os.path.isfile(sh.path(f))]
            if not files:
                io.err("tail: no files remaining\n")
                return 1
        last = files[-1]
        while True:
            time.sleep(0.25)
            for f in files:
                try:
                    text = sh.slurp(sh.path(f))
                except (OSError, UnicodeDecodeError):
                    continue
                if len(text) < seen.get(f, 0):
                    io.err("tail: %s: file truncated\n" % f)
                    seen[f] = 0
                if len(text) > seen.get(f, 0):
                    if f != last and len(files) > 1:
                        yield "\n==> %s <==\n" % f
                        last = f
                    yield text[seen.get(f, 0):]
                    seen[f] = len(text)
    return status
def t_wc(sh, argv, io):
    o, files = options("wc", argv[1:], "lwcmL", "", {"--lines": "l", "--words": "w", "--bytes": "c", "--chars": "m"})
    kinds = [k for k in "lwmc" if k in o] or ["l", "w", "c"]
    rows, totals, status = [], {"l": 0, "w": 0, "c": 0, "m": 0}, 0
    for f in (files or ["-"]):
        bad = [0]
        text = "".join(list(feed(sh, io, "wc", [f], bad)))
        if bad[0]:
            status = 1
            continue
        c = {"l": text.count("\n"), "w": len(text.split()), "c": len(text.encode()), "m": len(text)}
        for k in c:
            totals[k] += c[k]
        rows.append((c, None if f == "-" else f))
    if len(rows) > 1:
        rows.append((totals, "total"))
    wide = 1 if len(kinds) == 1 and len(rows) == 1 else 7 if not files else max([len(str(totals["c"]))] + [1])
    for c, name in rows:
        yield " ".join([str(c[k]).rjust(wide) for k in kinds]) + ("" if name is None else " " + name) + "\n"
    return status
def _bre(p):  # a basic pattern of grep and sed as re understands it
    out, i = "", 0
    while i < len(p):
        c = p[i]
        if c == "\\" and i + 1 < len(p):
            d = p[i + 1]
            out += d if d in "(){}|+?" else r"\b" if d in "<>" else "\\" + d
            i += 2
        elif c == "[":
            j = i + 1
            if p[j:j + 1] == "^":
                j += 1
            if p[j:j + 1] == "]":
                j += 1
            while j < len(p) and p[j] != "]":
                j = p.find(":]", j) + 2 if p.startswith("[:", j) and p.find(":]", j) > 0 else j + 1
            out += _classes(p[i:j + 1])
            i = j + 1
        elif c in "(){}|+?":
            out += "\\" + c
            i += 1
        else:
            out += c
            i += 1
    return out
def _classes(s):
    for a, b in (("[:alpha:]", "a-zA-Z"), ("[:digit:]", "0-9"), ("[:alnum:]", "a-zA-Z0-9"), ("[:upper:]", "A-Z"), ("[:lower:]", "a-z"), ("[:space:]", " \\t\\n\\r\\f\\v"), ("[:blank:]", " \\t"),
                 ("[:punct:]", "!-/:-@\\[-`{-~"), ("[:xdigit:]", "0-9a-fA-F")):
        s = s.replace(a, b)
    return s
def _ere(p):
    return _classes(p).replace(r"\<", r"\b").replace(r"\>", r"\b")
def pattern(name, p, extended, fixed=False, nocase=False, words=False, lines=False):
    rx = re.escape(p) if fixed else _ere(p) if extended else _bre(p)
    if words:
        rx = r"\b(?:" + rx + r")\b"
    if lines:
        rx = "^(?:" + rx + ")$"
    try:
        return re.compile(rx, re.I if nocase else 0)
    except Exception:
        raise Failed("%s: Unmatched [, [^, [:, [., or [=" % name if "[" in p else "%s: Invalid regular expression" % name, 2)
)py" R"py(def t_grep(sh, argv, io):
    name = argv[0]
    o, rest = options(name, argv[1:], "ivnclLqrRsEFwxohHP", "eAmBCf", {"--ignore-case": "i", "--invert-match": "v", "--line-number": "n", "--count": "c", "--files-with-matches": "l", "--quiet": "q",
                                                                      "--recursive": "r", "--extended-regexp": "E", "--fixed-strings": "F", "--word-regexp": "w", "--only-matching": "o",
                                                                      "--color": "s", "--colour": "s", "--no-messages": "s", "--regexp": "e", "--max-count": "m", "--line-regexp": "x", "--silent": "q"})
    if "e" in o:
        pats = "\n".join(o["+e"]).split("\n")
    elif rest:
        pats, rest = rest[0].split("\n"), rest[1:]
    else:
        raise Failed("Usage: grep [OPTION]... PATTERNS [FILE]...\nTry 'grep --help' for more information.", 2)
    rxs = [pattern(name, p, "E" in o or "P" in o or name == "egrep", "F" in o or name == "fgrep", "i" in o, "w" in o, "x" in o) for p in pats]
    files, deep = rest, "r" in o or "R" in o
    if deep:
        all = []
        for f in (files or ["."]):
            p = sh.path(f)
            if os.path.isdir(p):
                for d, ds, fs in os.walk(p):
                    ds.sort()
                    for x in sorted(fs):
                        full = d.rstrip("/") + "/" + x
                        all.append(full if f.startswith("/") else (full[len(sh.cwd.rstrip("/")) + 1:] if f == "." and not files else f.rstrip("/") + full[len(p.rstrip("/")):]))
            else:
                all.append(f)
        files = all
    named = ("H" in o or len(files) > 1 or deep) and "h" not in o
    most = whole(name, o["m"]) if "m" in o else -1
    before = whole(name, o.get("B", o.get("C", "0")))
    after = whole(name, o.get("A", o.get("C", "0")))
    any_, wrong = False, False
    for f in (files or ["-"]):
        bad, hits, n, keep, owed, last = [0], 0, 0, [], 0, 0
        front = (f + ":") if named and f != "-" else ("(standard input):" if named else "")
        if f != "-" and os.path.isdir(sh.path(f)):
            if "s" not in o:
                io.err("%s: %s: Is a directory\n" % (name, f))
            continue
        for l in feed(sh, io, name, [f], bad) if "s" not in o else feed(sh, IOless(io), name, [f], bad):
            n += 1
            row = l[:-1] if l.endswith("\n") else l
            found = [m for m in [rx.search(row) for rx in rxs] if m]
            if bool(found) == ("v" in o):
                if owed > 0:
                    yield (front.replace(":", "-") if front else "") + (("%d-" % n) if "n" in o else "") + row + "\n"
                    owed, last = owed - 1, n
                elif before:
                    keep = (keep + [(n, row)])[-before:]
                continue
            hits += 1
            any_ = True
            if "q" in o:
                return 0
            if "c" not in o and "l" not in o and "L" not in o:
                if (before or after) and last and n - len(keep) > last + 1:
                    yield "--\n"
                for kn, krow in keep:
                    yield (front.replace(":", "-") if front else "") + (("%d-" % kn) if "n" in o else "") + krow + "\n"
                keep = []
                if "o" in o and "v" not in o:
                    for rx in rxs:
                        for m in rx.finditer(row):
                            if m.group(0) != "":
                                yield front + (("%d:" % n) if "n" in o else "") + m.group(0) + "\n"
                else:
                    yield front + (("%d:" % n) if "n" in o else "") + row + "\n"
                owed, last = after, n
            if most >= 0 and hits >= most:
                break
        wrong = wrong or bad[0] > 0
        if "c" in o:
            yield front + str(hits) + "\n"
        elif "l" in o and hits:
            yield ("(standard input)" if f == "-" else f) + "\n"
        elif "L" in o and not hits:
            yield ("(standard input)" if f == "-" else f) + "\n"
    return 2 if wrong and not any_ else 0 if any_ else 1
class IOless:  # the same input, and nobody hears of mistakes
    def __init__(self, io):
        self.inp, self.out, self.errfd, self.joined = io.inp, io.out, io.errfd, io.joined
    def err(self, text):
        pass
def _key(spec, sep):  # sort -k 2,3n -t :
    m = re.fullmatch(r"(\d+)(?:\.(\d+))?([a-zA-Z]*)(?:,(\d+)(?:\.(\d+))?([a-zA-Z]*))?", spec)
    if not m:
        raise Failed("sort: invalid number at field start: invalid count at start of \u2018%s\u2019" % spec, 2)
    a, b, kinds = int(m.group(1)), int(m.group(4)) if m.group(4) else None, (m.group(3) or "") + (m.group(6) or "")
    def of(row):
        cols = row.split(sep) if sep is not None else row.split()
        return (sep if sep is not None else " ").join(cols[a - 1:b])
    return of, kinds
def _numeric(s):
    m = re.match(r"\s*(-?\d*\.?\d+(?:[eE][-+]?\d+)?|-?\d+\.?)", s)
    return float(m.group(1)) if m else 0.0
def _human(s):
    m = re.match(r"\s*(-?\d*\.?\d+)([KMGTPkmgtp]?)", s)
    return float(m.group(1)) * 1024.0 ** " KMGTP".index(m.group(2).upper() or " ") if m else 0.0
def t_sort(sh, argv, io):
    o, files = options("sort", argv[1:], "nrufbhVsczgdiM", "kto", {"--reverse": "r", "--numeric-sort": "n", "--unique": "u", "--ignore-case": "f", "--key": "k", "--field-separator": "t",
                                                                 "--output": "o", "--human-numeric-sort": "h", "--version-sort": "V", "--check": "c"})
    bad = [0]
    rows = [l[:-1] if l.endswith("\n") else l for l in feed(sh, io, "sort", files, bad)]
    of, kinds = (lambda r: r), ""
    if "k" in o:
        of, kinds = _key(o["k"], o.get("t"))
    def key(r):
        v = of(r)
        if "n" in o or "g" in o or "n" in kinds or "g" in kinds:
            return (_numeric(v), v if "s" not in o else "")
        if "h" in o or "h" in kinds:
            return (_human(v), v)
        if "V" in o or "V" in kinds:
            return ([(0, int(x)) if x.isdigit() else (1, x) for x in re.findall(r"\d+|\D+", v)], v)
        v = v.lstrip() if "b" in o or "b" in kinds else v
        return (worded(sh, v.lower() if "f" in o or "f" in kinds else v), worded(sh, r) if "s" not in o and "u" not in o else "")
    if "c" in o:
        for k in range(1, len(rows)):
            if key(rows[k]) < key(rows[k - 1]):
                io.err("sort: %s:%d: disorder: %s\n" % (files[0] if files else "-", k + 1, rows[k]))
                return 1
        return 0
    rows.sort(key=key, reverse="r" in o or "r" in kinds)
    if "u" in o:
        out, last = [], None
        for r in rows:
            k = key(r)[0]
            if out and k == last:
                continue
            out.append(r)
            last = k
        rows = out
    text = "".join([r + "\n" for r in rows])
    if "o" in o:
        with open(sh.path(o["o"]), "w") as f:
            f.write(text)
    elif text:
        yield text
    return 2 if bad[0] else 0
def t_uniq(sh, argv, io):
    o, files = options("uniq", argv[1:], "cdui", "fsw", {"--count": "c", "--repeated": "d", "--unique": "u", "--ignore-case": "i"})
    bad, last, n = [0], None, 0
    skip = whole("uniq", o.get("f", "0"))
    def same(a, b):
        if skip:
            a, b = " ".join(a.split()[skip:]), " ".join(b.split()[skip:])
        return a.lower() == b.lower() if "i" in o else a == b
    def out(row, n):
        if ("d" in o and n < 2) or ("u" in o and n > 1):
            return ""
        return ("%7d %s\n" % (n, row)) if "c" in o else row + "\n"
    for l in feed(sh, io, "uniq", files[:1], bad):
        row = l[:-1] if l.endswith("\n") else l
        if last is not None and same(row, last):
            n += 1
            continue
        if last is not None:
            s = out(last, n)
            if s:
                yield s
        last, n = row, 1
    if last is not None:
        s = out(last, n)
        if s:
            yield s
    return 1 if bad[0] else 0
def _list(name, spec):  # 1,3-5,7- as a function that says whether a place counts
    spans = []
    for part in spec.split(","):
        m = re.fullmatch(r"(\d*)(-?)(\d*)", part)
        if not m or part in ("", "-"):
            raise Failed("%s: invalid field value \u2018%s\u2019\nTry '%s --help' for more information." % (name, part, name), 1)
        a = int(m.group(1)) if m.group(1) else 1
        b = (int(m.group(3)) if m.group(3) else 1 << 30) if m.group(2) else a
        if a == 0:
            raise Failed("%s: fields are numbered from 1\nTry '%s --help' for more information." % (name, name), 1)
        spans.append((a, b))
    return lambda k: bool([1 for a, b in spans if a <= k <= b])
def t_cut(sh, argv, io):
    o, files = options("cut", argv[1:], "sn", "dfcbO", {"--delimiter": "d", "--fields": "f", "--characters": "c", "--only-delimited": "s", "--bytes": "b", "--output-delimiter": "O"})
    bad = [0]
    if "f" not in o and "c" not in o and "b" not in o:
        raise Failed("cut: you must specify a list of bytes, characters, or fields\nTry 'cut --help' for more information.", 1)
    picks = _list("cut", o.get("f") or o.get("c") or o.get("b"))
    d = o.get("d", "\t")
    if len(d) != 1:
        raise Failed("cut: the delimiter must be a single character\nTry 'cut --help' for more information.", 1)
    for l in feed(sh, io, "cut", files, bad):
        row = l[:-1] if l.endswith("\n") else l
        if "f" in o:
            if d not in row:
                if "s" not in o:
                    yield row + "\n"
                continue
            cols = row.split(d)
            yield o.get("O", d).join([c for k, c in enumerate(cols) if picks(k + 1)]) + "\n"
        else:
            yield "".join([c for k, c in enumerate(row) if picks(k + 1)]) + "\n"
    return 1 if bad[0] else 0
)py" R"py(def _set(s):  # a-z, [:upper:], \n
    s = _bashx.unescape(s)[0] if "\\" in s else s
    for a, b in (("[:upper:]", "ABCDEFGHIJKLMNOPQRSTUVWXYZ"), ("[:lower:]", "abcdefghijklmnopqrstuvwxyz"), ("[:digit:]", "0123456789"), ("[:space:]", " \t\n\r\f\v"), ("[:blank:]", " \t"),
                 ("[:alpha:]", "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"), ("[:alnum:]", "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"),
                 ("[:punct:]", "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~")):
        s = s.replace(a, b)
    out, i = "", 0
    while i < len(s):
        if i + 2 < len(s) and s[i + 1] == "-" and ord(s[i]) <= ord(s[i + 2]):
            out += "".join([chr(c) for c in range(ord(s[i]), ord(s[i + 2]) + 1)])
            i += 3
        else:
            out += s[i]
            i += 1
    return out
def t_tr(sh, argv, io):
    o, sets = options("tr", argv[1:], "dscCt", "", {"--delete": "d", "--squeeze-repeats": "s", "--complement": "c"})
    if not sets or (len(sets) < 2 and "d" not in o and "s" not in o):
        raise Failed("tr: missing operand%s\nTry 'tr --help' for more information." % (" after \u2018%s\u2019" % sets[0] if sets else ""), 1)
    a, b = _set(sets[0]), _set(sets[1]) if len(sets) > 1 else ""
    inverse = "c" in o or "C" in o
    table = {}
    if b and "d" not in o and not inverse:
        for k, c in enumerate(a):
            table[c] = b[min(k, len(b) - 1)]
    squeeze = (b if (len(sets) > 1) else a) if "s" in o else ""
    for l in io.inp.lines():
        out, last = [], None
        for c in l:
            within = (c in a) != inverse
            if "d" in o:
                if within:
                    continue
            elif inverse and within and b:
                c = b[-1]
            elif c in table:
                c = table[c]
            if squeeze and c == last and c in squeeze:
                continue
            out.append(c)
            last = c
        yield "".join(out)
    return 0
def t_tee(sh, argv, io):
    o, files = options("tee", argv[1:], "ai", "", {"--append": "a"})
    outs, status = [], 0
    for f in files:
        path = sh.path(f)
        try:
            outs.append(open(path, "a" if "a" in o else "w"))
        except OSError as e:
            io.err("tee: %s: %s\n" % (f, why(e)))
            status = 1
    try:
        for l in io.inp.lines():
            for f in outs:
                f.write(l)
                f.flush()
            yield l
    finally:
        for f in outs:
            f.close()
    return status
def t_rev(sh, argv, io):
    bad = [0]
    for l in feed(sh, io, "rev", argv[1:], bad):
        yield (l[:-1][::-1] + "\n") if l.endswith("\n") else l[::-1]
    return 1 if bad[0] else 0
def t_nl(sh, argv, io):
    bad, n = [0], 0
    for l in feed(sh, io, "nl", [a for a in argv[1:] if not a.startswith("-")], bad):
        if l.strip("\n") == "":
            yield "       " + l
        else:
            n += 1
            yield "%6d\t%s" % (n, l)
    return 1 if bad[0] else 0
def t_seq(sh, argv, io):
    o, args = {}, []
    a = argv[1:]
    while a:
        if a[0] == "-s" and len(a) > 1:
            o["s"], a = a[1], a[2:]
        elif a[0] == "-w":
            o["w"], a = True, a[1:]
        elif a[0] == "-f" and len(a) > 1:
            o["f"], a = a[1], a[2:]
        else:
            args.append(a[0])
            a = a[1:]
    if not args or len(args) > 3:
        raise Failed("seq: missing operand\nTry 'seq --help' for more information." if not args else "seq: extra operand \u2018%s\u2019\nTry 'seq --help' for more information." % args[3], 1)
    try:
        nums = [float(x) for x in args]
    except ValueError:
        raise Failed("seq: invalid floating point argument: \u2018%s\u2019\nTry 'seq --help' for more information." % [x for x in args if not re.fullmatch(r"-?\d*\.?\d+", x)][0], 1)
    first, step, last = (1.0, 1.0, nums[0]) if len(nums) == 1 else (nums[0], 1.0, nums[1]) if len(nums) == 2 else (nums[0], nums[1], nums[2])
    if step == 0:
        raise Failed("seq: invalid Zero increment value: \u2018%s\u2019\nTry 'seq --help' for more information." % args[1], 1)
    places = max([len(x.split(".")[1]) if "." in x else 0 for x in args])
    wide = max(len(("%." + str(places) + "f") % first), len(("%." + str(places) + "f") % last)) if "w" in o else 0
    sep, v, k, out = o.get("s", "\n"), first, 0, []
    while (v <= last + 1e-9) if step > 0 else (v >= last - 1e-9):
        out.append((o["f"] % v) if "f" in o else (("%." + str(places) + "f") % v).rjust(wide, "0") if wide else ("%." + str(places) + "f") % v)
        k += 1
        v = first + k * step
        if len(out) >= 512:
            yield sep.join(out) + sep
            out = []
            _linux.costs(0.0005)
    if out:
        yield sep.join(out) + "\n"
    return 0
def t_yes(sh, argv, io):
    s = (" ".join(argv[1:]) or "y") + "\n"
    while True:
        _linux.costs(0.00005)
        yield s
def t_xargs(sh, argv, io):
    o, cmd = {}, argv[1:]
    while cmd and cmd[0].startswith("-"):
        if cmd[0] in ("-n", "-I", "-d", "-L", "-P") and len(cmd) > 1:
            o[cmd[0][1]], cmd = cmd[1], cmd[2:]
        elif cmd[0][:2] in ("-n", "-I", "-d", "-L") and len(cmd[0]) > 2:
            o[cmd[0][1]], cmd = cmd[0][2:], cmd[1:]
        elif cmd[0] in ("-0", "-r", "-t", "--no-run-if-empty", "--null"):
            o[cmd[0].lstrip("-")[0]], cmd = True, cmd[1:]
        else:
            raise Failed("xargs: invalid option -- '%s'" % cmd[0][1:2], 1)
    cmd = cmd or ["echo"]
    text = io.inp.read()
    if "I" in o or "L" in o:
        items = [l for l in text.split("\n") if l.strip() != ""]
    elif "d" in o:
        items = [x for x in text.split(_bashx.unescape(o["d"])[0]) if x != ""]
    else:
        items = [_bashx.text(sh, w, io) for w in _words(text)]
    status = 0
    below = _bashx.IO(_bashx.Text(""), io.out, io.err, io.errfd, io.joined)
    if "I" in o:
        for it in items:
            s = yield from sh.call([c.replace(o["I"], it.strip()) for c in cmd], below)
            status = 123 if s else status
        return status
    per = whole("xargs", o["n"]) if "n" in o else (1 if "L" in o else 0)
    if not items and ("r" in o or "n" in o):
        return 0
    batches = [items[k:k + per] for k in range(0, len(items), per)] if per else [items]
    for b in batches:
        s = yield from sh.call(cmd + b, below)
        status = 123 if s else status
    return status
def _words(text):
    import _bashp
    try:
        return [t[1] for t in _bashp.Lexer(text.replace("\n", " ")).run() if t[0] == "w"]
    except Exception:
        return [[("l", w, 1)] for w in text.split()]
def t_basename(sh, argv, io):
    args = [a for a in argv[1:] if a not in ("-a", "-z", "--")]
    suffix = None
    if args and args[0] == "-s" and len(args) > 1:
        suffix, args = args[1], args[2:]
    elif len(args) == 2 and "-a" not in argv:
        suffix, args = args[1], args[:1]
    if not args:
        raise Failed("basename: missing operand\nTry 'basename --help' for more information.", 1)
    for a in args:
        b = a.rstrip("/").rsplit("/", 1)[-1] or "/"
        if suffix and b.endswith(suffix) and b != suffix:
            b = b[:-len(suffix)]
        yield b + "\n"
    return 0
def t_dirname(sh, argv, io):
    args = [a for a in argv[1:] if a != "--"]
    if not args:
        raise Failed("dirname: missing operand\nTry 'dirname --help' for more information.", 1)
    for a in args:
        s = a.rstrip("/")
        yield (("/" if a.startswith("/") else ".") if "/" not in s else (s.rsplit("/", 1)[0] or "/")) + "\n"
    return 0
def t_expr(sh, argv, io):
    a = argv[1:]
    if not a:
        raise Failed("expr: missing operand\nTry 'expr --help' for more information.", 2)
    def num(s):
        if not re.fullmatch(r"-?\d+", s):
            raise Failed("expr: non-integer argument", 2)
        return int(s)
    if a[0] == "length" and len(a) == 2:
        v = str(len(a[1]))
    elif a[0] == "substr" and len(a) == 4:
        v = a[1][max(0, num(a[2]) - 1):max(0, num(a[2]) - 1) + num(a[3])]
    elif a[0] == "index" and len(a) == 3:
        v = str(min([a[1].find(c) + 1 for c in a[2] if c in a[1]] or [0]))
    elif len(a) == 3 and a[1] == ":":
        m = re.match(_bre_of(a[2]), a[0])
        v = (m.group(1) if m and m.groups() else str(len(m.group(0))) if m else "0" if "\\(" not in a[2] else "")
    elif len(a) == 1:
        v = a[0]
    else:
        try:
            i = [0]
            def level(k):
                ops = (("|",), ("&",), ("=", "==", "!=", "<", "<=", ">", ">="), ("+", "-"), ("*", "/", "%"))
                if k == len(ops):
                    t = a[i[0]] if i[0] < len(a) else None
                    if t is None:
                        raise Failed("expr: syntax error: missing argument after \u2018%s\u2019" % a[-1], 2)
                    i[0] += 1
                    if t == "(":
                        x = level(0)
                        i[0] += 1
                        return x
                    return t
                x = level(k + 1)
                while i[0] < len(a) and a[i[0]] in ops[k]:
                    op = a[i[0]]
                    i[0] += 1
                    y = level(k + 1)
                    if k == 0:
                        x = x if x not in ("", "0") else y
                    elif k == 1:
                        x = x if x not in ("", "0") and y not in ("", "0") else "0"
                    elif k == 2:
                        both = re.fullmatch(r"-?\d+", x) and re.fullmatch(r"-?\d+", y)
                        l, r = (int(x), int(y)) if both else (x, y)
                        x = "1" if {"=": l == r, "==": l == r, "!=": l != r, "<": l < r, "<=": l <= r, ">": l > r, ">=": l >= r}[op] else "0"
                    else:
                        l, r = num(x), num(y)
                        if op in "/%" and r == 0:
                            raise Failed("expr: division by zero", 2)
                        q = abs(l) // abs(r) * (1 if (l < 0) == (r < 0) else -1) if op in "/%" else 0
                        x = str(l + r if op == "+" else l - r if op == "-" else l * r if op == "*" else q if op == "/" else l - q * r)
                return x
            v = level(0)
            if i[0] < len(a):
                raise Failed("expr: syntax error: unexpected argument \u2018%s\u2019" % a[i[0]], 2)
        except IndexError:
            raise Failed("expr: syntax error", 2)
    yield v + "\n"
    return 1 if v in ("", "0") else 0
)py" R"py(def _bre_of(p):
    return _bre(p)
def t_date(sh, argv, io):
    args, utc, form, when, status = argv[1:], False, None, None, 0
    i = 0
    while i < len(args):
        a = args[i]
        if a in ("-u", "--utc", "--universal"):
            utc = True
        elif a.startswith("+"):
            form = a[1:]
        elif a in ("-I", "--iso-8601"):
            form = "%Y-%m-%d"
        elif a.startswith("-I") or a.startswith("--iso-8601="):
            form = "%Y-%m-%dT%H:%M:%S+00:00"
        elif a in ("-R", "--rfc-email"):
            form = "%a, %d %b %Y %H:%M:%S +0000"
        elif a in ("-d", "--date", "-s", "--set", "-r", "--reference") or re.match(r"--(date|set|reference)=|-[dsr].", a):
            kind = a[2] if a.startswith("--") else a[1]
            if a.startswith("--") and "=" in a:
                v = a.split("=", 1)[1]
            elif not a.startswith("--") and len(a) > 2:
                v = a[2:]
            else:
                i += 1
                if i >= len(args):
                    raise Failed("date: option requires an argument -- '%s'\nTry 'date --help' for more information." % kind, 1)
                v = args[i]
            if kind == "r":
                try:
                    when = int(os.stat(sh.path(v)).st_mtime)
                except OSError as e:
                    raise Failed("date: %s: %s" % (v, why(e)), 1)
            else:
                when = _bashx.when(v, time.time())
                if when is None:
                    raise Failed("date: invalid date \u2018%s\u2019" % v, 1)
                if kind == "s":
                    if sh.root:
                        raise Failed("date: (the lab's clock cannot be set: it is the time of the circuit itself)", 1)
                    io.err("date: cannot set date: Operation not permitted\n")
                    status = 1
        elif a.startswith("-"):
            raise Failed("date: invalid option -- '%s'\nTry 'date --help' for more information." % a[1:2], 1)
        else:
            raise Failed("date: invalid date \u2018%s\u2019" % a, 1)
        i += 1
    t = time.gmtime(when) if when is not None else time.localtime()
    form = form if form is not None else "%a %e %b %H:%M:%S UTC %Y"
    def one(m):  # %d, and as GNU's date has it: %-d without what fills it up, %_d with blanks, %^a in capitals
        flag, code = m.group(1), m.group(2)
        v = ("%09d" % int((time.time() % 1) * 1e9) if code == "N" and when is None else "000000000" if code == "N" else str(int(time.time()) if when is None else when) if code == "s"
             else "UTC" if code == "Z" else "+0000" if code == "z" else "+00:00" if code == ":z" else time.strftime("%" + code, t))
        if flag == "-":
            v = v.lstrip("0 ") or "0"
        elif flag == "_":
            v = (v.lstrip("0") or "0").rjust(len(v))
        elif flag == "0":
            v = v.replace(" ", "0")
        elif flag == "^":
            v = v.upper()
        return v
    yield re.sub(r"%([-_0^]?)(:z|[a-zA-Z%])", one, form) + "\n"
    return status
def _digest(kind):
    def run(sh, argv, io):
        import hashlib
        status = 0
        for f in ([a for a in argv[1:] if not a.startswith("-") or a == "-"] or ["-"]):
            try:
                data = io.inp.read().encode() if f == "-" else open(sh.path(f), "rb").read()
            except OSError as e:
                io.err("%s: %s: %s\n" % (argv[0], f, why(e)))
                status = 1
                continue
            yield "%s  %s\n" % (getattr(hashlib, kind)(data).hexdigest(), f)
        return status
    return run
def t_base64(sh, argv, io):
    import base64
    o, files = options("base64", argv[1:], "di", "w", {"--decode": "d", "--wrap": "w", "--ignore-garbage": "i"})
    f = files[0] if files else "-"
    try:
        if "d" in o:
            text = io.inp.read() if f == "-" else sh.slurp(sh.path(f))
            try:
                yield base64.b64decode("".join(text.split())).decode()
            except Exception:
                raise Failed("base64: invalid input", 1)
        else:
            data = io.inp.read().encode() if f == "-" else open(sh.path(f), "rb").read()
            s = base64.b64encode(data).decode()
            wide = whole("base64", o.get("w", "76"))
            yield ("\n".join([s[k:k + wide] for k in range(0, len(s), wide)]) if wide else s) + "\n"
    except OSError as e:
        raise Failed("base64: %s: %s" % (f, why(e)), 1)
    return 0
def t_xxd(sh, argv, io):
    files = [a for a in argv[1:] if not a.startswith("-")]
    plain = "-p" in argv or "-ps" in argv
    try:
        data = io.inp.read().encode() if not files else open(sh.path(files[0]), "rb").read()
    except OSError as e:
        raise Failed("%s: %s: %s" % (argv[0], files[0], why(e)), 1)
    if plain:
        h = data.hex()
        yield "".join([h[k:k + 60] + "\n" for k in range(0, len(h), 60)])
        return 0
    canon = argv[0] == "hexdump"
    if canon and "-C" not in argv:
        for k in range(0, len(data), 16):
            row = data[k:k + 16]
            yield "%07x %s\n" % (k, " ".join(["%04x" % (row[j] | (row[j + 1] << 8 if j + 1 < len(row) else 0)) for j in range(0, len(row), 2)]))
        yield "%07x\n" % len(data)
        return 0
    for k in range(0, len(data), 16):
        row = data[k:k + 16]
        seen = "".join([chr(b) if 32 <= b < 127 else "." for b in row])
        if canon:
            h = " ".join(["%02x" % b for b in row[:8]]) + "  " + " ".join(["%02x" % b for b in row[8:]])
            yield "%08x  %-49s |%s|\n" % (k, h, seen)
        else:
            h = " ".join(["".join(["%02x" % b for b in row[j:j + 2]]) for j in range(0, len(row), 2)])
            yield "%08x: %-39s  %s\n" % (k, h, seen)
    if canon:
        yield "%08x\n" % len(data)
    return 0
def t_bc(sh, argv, io):  # sums with places behind the point, as scripts use it: echo "scale=2; 10/3" | bc
    scale, names, status, base = [20 if "-l" in argv else 0], {}, 0, {"ibase": 10, "obase": 10}
    files = [a for a in argv[1:] if not a.startswith("-")]
    bad = [0]
    import math
    def cut(v):
        if base["obase"] != 10 and (isinstance(v, int) or v == int(v)):  # (whole numbers only: what is behind the point stays as it is)
            n, digits, ob = abs(int(v)), [], base["obase"]
            while n or not digits:
                digits.append(n % ob)
                n //= ob
            wide = len(str(ob - 1))
            return ("-" if v < 0 else "") + "".join(["0123456789ABCDEF"[d] if ob <= 16 else " " + str(d).rjust(wide, "0") for d in reversed(digits)])
        if isinstance(v, int):
            return str(v)
        if scale[0] == 0:
            return str(int(v))
        s = ("%." + str(scale[0] + 6) + "f") % (v + (1e-12 if v >= 0 else -1e-12) * max(1.0, abs(v)))
        s = s[:-6] if scale[0] <= 9 else ("%." + str(scale[0]) + "f") % v  # (cut, not rounded, as bc does; beyond 15 digits a double knows no more)
        if scale[0] and abs(v) < 1 and v != 0:
            s = s.replace("0.", ".", 1)
        return s
    def value(text):
        toks = re.findall(r"[0-9A-F]*\.[0-9A-F]+|[0-9A-F]+\.?|[A-Za-z_]\w*|==|!=|<=|>=|&&|\|\||[-+*/%^()<>!]", text)
        i = [0]
        def peek():
            return toks[i[0]] if i[0] < len(toks) else None
        def atom():
            t = peek()
            if t is None:
                raise Failed("(standard_in) 1: syntax error", 1)
            i[0] += 1
            if t == "(":
                v = level(0)
                i[0] += 1
                return v
            if t == "-":
                return -power()
            if t == "!":
                return 0 if atom() else 1
            if t[0].isdigit() or t[0] == "." or t[0] in "ABCDEF":
                ib = base["ibase"]
                if ib == 10 and t.replace(".", "").isdigit():
                    return float(t) if "." in t else int(t)
                whole_, dot, frac = t.partition(".")  # (a digit that the base does not have counts as its highest, as in bc)
                digit = lambda ch: int(ch, 16) if len(t) == 1 else min(int(ch, 16), ib - 1)
                n = 0
                for ch in whole_:
                    n = n * ib + digit(ch)
                if not frac:
                    return n
                return n + sum([digit(ch) * float(ib) ** -(k + 1) for k, ch in enumerate(frac)])
            if peek() == "(":
                i[0] += 1
                v = level(0)
                i[0] += 1
                fn = {"sqrt": math.sqrt, "s": math.sin, "c": math.cos, "a": math.atan, "l": math.log, "e": math.exp, "length": lambda x: len(str(x).replace(".", "").lstrip("-")), "scale": lambda x: scale[0]}.get(t)
                if fn is None:
                    raise Failed("Runtime error (func=(main), adr=4): Function %s not defined." % t, 1)
                return fn(v)
            if t == "scale":
                return scale[0]
            if t in base:
                return base[t]
            return names.get(t, 0)
        def power():
            v = atom()
            if peek() == "^":
                i[0] += 1
                v = v ** power()
            return v
        ops = (("||",), ("&&",), ("==", "!=", "<", "<=", ">", ">="), ("+", "-"), ("*", "/", "%"))
        def level(k):
            if k == len(ops):
                return power()
            v = level(k + 1)
            while peek() in ops[k]:
                op = peek()
                i[0] += 1
                w = level(k + 1)
                if op in ("/", "%") and w == 0:
                    raise Failed("Runtime error (func=(main), adr=3): Divide by zero", 1)
                if op == "/":
                    v = (abs(v) // abs(w) * (1 if (v < 0) == (w < 0) else -1)) if scale[0] == 0 and isinstance(v, int) and isinstance(w, int) else v / w
                    if scale[0] == 0:
                        v = int(v)
                else:
                    v = {"+": lambda: v + w, "-": lambda: v - w, "*": lambda: v * w, "%": lambda: v - w * int(v / w), "==": lambda: int(v == w), "!=": lambda: int(v != w), "<": lambda: int(v < w),
                         "<=": lambda: int(v <= w), ">": lambda: int(v > w), ">=": lambda: int(v >= w), "&&": lambda: int(bool(v) and bool(w)), "||": lambda: int(bool(v) or bool(w))}[op]()
            return v
        v = level(0)
        if i[0] < len(toks):
            raise Failed("(standard_in) 1: syntax error", 1)
        return v
    for l in feed(sh, io, "bc", files, bad):
        for part in l.split("#")[0].split(";"):
            part = part.strip()
            if part in ("", "quit"):
                if part == "quit":
                    return status
                continue
            try:
                m = re.fullmatch(r"([A-Za-z_]\w*)\s*=\s*(.+)", part)
                if m and not part.startswith("=="):
                    v = value(m.group(2))
                    if m.group(1) == "scale":
                        scale[0] = int(v)
                    elif m.group(1) in base:
                        if not 2 <= int(v) <= (16 if m.group(1) == "ibase" else 999):
                            raise Failed("Runtime error (func=(main), adr=6): %s" % ("ibase too large, set to 16" if m.group(1) == "ibase" else "obase too small, set to 2"), 1)
                        base[m.group(1)] = int(v)
                    else:
                        names[m.group(1)] = v
                else:
                    yield cut(value(part)) + "\n"
            except Failed as e:
                io.err(e.text + "\n")
                status = 1
            except (ValueError, OverflowError, ZeroDivisionError):
                io.err("Runtime error (func=(main), adr=3): Math error\n")
                status = 1
    return status
)py" R"py(def t_comm(sh, argv, io):  # two sorted files side by side: only in the first, only in the second, in both
    o, files = options("comm", argv[1:], "123", "", {})
    if len(files) != 2:
        raise Failed("comm: missing operand%s\nTry 'comm --help' for more information." % (" after \u2018%s\u2019" % files[-1] if files else ""), 1)
    bad = [0]
    a = [l.rstrip("\n") for l in feed(sh, io, "comm", [files[0]], bad)]
    b = [l.rstrip("\n") for l in feed(sh, io, "comm", [files[1]], bad)]
    if bad[0]:
        return 1
    wa, wb = [worded(sh, x) for x in a], [worded(sh, x) for x in b]
    wrong = [k + 1 for k, rows in enumerate((wa, wb)) if any([rows[n] < rows[n - 1] for n in range(1, len(rows))])]
    i, j, second = 0, 0, "" if "1" in o else "\t"
    third = second + ("" if "2" in o else "\t")
    while i < len(a) or j < len(b):
        if j >= len(b) or (i < len(a) and wa[i] < wb[j]):
            if "1" not in o:
                yield a[i] + "\n"
            i += 1
        elif i >= len(a) or wb[j] < wa[i]:
            if "2" not in o:
                yield second + b[j] + "\n"
            j += 1
        else:
            if "3" not in o:
                yield third + a[i] + "\n"
            i, j = i + 1, j + 1
    for k in wrong:
        io.err("comm: file %d is not in sorted order\n" % k)
    if wrong:
        io.err("comm: input is not in sorted order\n")
    return 1 if wrong else 0
def t_fold(sh, argv, io):
    o, files = options("fold", argv[1:], "sb", "w", {"--width": "w", "--spaces": "s", "--bytes": "b"})
    wide, bad = whole("fold", o.get("w", "80"), "invalid number of columns"), [0]
    if wide < 1:
        raise Failed("fold: invalid number of columns: \u2018%s\u2019" % o.get("w"), 1)
    for l in feed(sh, io, "fold", files, bad):
        end = "\n" if l.endswith("\n") else ""
        s = l[:-1] if end else l
        while len(s) > wide:
            cut = s.rfind(" ", 0, wide) + 1 if "s" in o and " " in s[:wide] else wide
            yield s[:cut] + "\n"
            s = s[cut:]
        yield s + end
    return 1 if bad[0] else 0
def t_expand(sh, argv, io):
    o, files = options("expand", argv[1:], "i", "t", {"--tabs": "t", "--initial": "i"})
    stop, bad = whole("expand", o.get("t", "8"), "tab size contains invalid character(s)"), [0]
    for l in feed(sh, io, "expand", files, bad):
        out = ""
        for c in l:
            out += " " * (stop - len(out) % stop) if c == "\t" else c
        yield out
    return 1 if bad[0] else 0
def t_column(sh, argv, io):
    o, files = options("column", argv[1:], "tx", "sco", {"--table": "t", "--separator": "s", "--output-separator": "o", "--output-width": "c"})
    bad = [0]
    rows = [l.rstrip("\n") for l in feed(sh, io, "column", files, bad)]
    if "t" not in o:
        yield "".join([r + "\n" for r in rows if r != ""])
        return 1 if bad[0] else 0
    sep = o.get("s")
    cells = []
    for r in rows:
        if r.strip() == "":
            continue
        if sep is None:
            cells.append(r.split())
        else:
            cells.append([x for x in re.split("[" + re.escape(sep) + "]+", r) if x != ""] or [""])
    wide = [0] * max([len(c) for c in cells] or [0])
    for c in cells:
        for k, x in enumerate(c):
            wide[k] = max(wide[k], len(x))
    gap = o.get("o", "  ")
    yield "".join([gap.join([x.ljust(wide[k]) if k < len(c) - 1 else x for k, x in enumerate(c)]) + "\n" for c in cells])
    return 1 if bad[0] else 0
def t_shuf(sh, argv, io):
    o, rest = options("shuf", argv[1:], "erz", "ni", {"--head-count": "n", "--input-range": "i", "--echo": "e", "--repeat": "r"})
    import random
    bad = [0]
    if "i" in o:
        m = re.fullmatch(r"(\d+)-(\d+)", o["i"])
        if not m or int(m.group(1)) > int(m.group(2)) + 1:
            raise Failed("shuf: invalid input range: \u2018%s\u2019" % o["i"], 1)
        rows = [str(k) for k in range(int(m.group(1)), int(m.group(2)) + 1)]
    elif "e" in o:
        rows = list(rest)
    else:
        rows = [l.rstrip("\n") for l in feed(sh, io, "shuf", rest, bad)]
    random.shuffle(rows)
    if "n" in o:
        rows = rows[:whole("shuf", o["n"], "invalid line count")]
    yield "".join([r + "\n" for r in rows])
    return 1 if bad[0] else 0
def t_factor(sh, argv, io):
    status = 0
    for a in (argv[1:] or io.inp.read().split()):
        if not a.isdigit():
            io.err("factor: \u2018%s\u2019 is not a valid positive integer\n" % a)
            status = 1
            continue
        n, d, parts = int(a), 2, []
        while d * d <= n:
            while n % d == 0:
                parts.append(d)
                n //= d
            d += 1 if d == 2 else 2
        if n > 1:
            parts.append(n)
        yield "%s:%s\n" % (a, "".join([" %d" % p for p in parts]))
    return status
def t_od(sh, argv, io):  # the bytes of a file, as numbers or as letters
    o, files = options("od", argv[1:], "cxbdov", "AtNjw", {"--address-radix": "A", "--format": "t", "--read-bytes": "N", "--skip-bytes": "j", "--width": "w"})
    try:
        data = io.inp.read().encode() if not files else b"".join([open(sh.path(f), "rb").read() for f in files])
    except OSError as e:
        raise Failed("od: %s: %s" % (files[0], why(e)), 1)
    data = data[whole("od", o.get("j", "0")):]
    if "N" in o:
        data = data[:whole("od", o["N"])]
    kind = "c" if "c" in o else "x2" if "x" in o else "o1" if "b" in o else "u2" if "d" in o else o.get("t", "o2")
    if kind in ("x", "o", "d", "u"):
        kind += "4" if kind in ("x", "d", "u") else "2"
    if kind not in ("c", "x1", "x2", "x4", "o1", "o2", "d1", "d2", "d4", "u1", "u2", "u4", "a"):
        raise Failed("od: invalid type string \u2018%s\u2019" % kind, 1)
    radix = o.get("A", "o")
    def where(k):
        return "" if radix == "n" else ("%07o" if radix == "o" else "%07d" if radix == "d" else "%06x") % k
    size = 1 if kind in ("c", "a") else int(kind[1])
    names = {0: "\\0", 7: "\\a", 8: "\\b", 9: "\\t", 10: "\\n", 11: "\\v", 12: "\\f", 13: "\\r"}
    last, starred = None, False
    for k in range(0, len(data), 16):
        row = data[k:k + 16]
        if row == last and "v" not in o:
            if not starred:
                yield "*\n"
            starred = True
            continue
        last, starred, cells = row, False, []
        for j in range(0, len(row), size):
            part = row[j:j + size] + bytes(size - len(row[j:j + size]))
            v = sum([b << 8 * n for n, b in enumerate(part)])
            if kind in ("c", "a"):
                cells.append((names.get(v) or (chr(v) if 32 <= v < 127 else "%03o" % v)).rjust(3))
            elif kind[0] == "x":
                cells.append(("%0" + str(2 * size) + "x") % v)
            elif kind[0] == "o":
                cells.append(("%0" + str({1: 3, 2: 6, 4: 11}[size]) + "o") % v)
            else:
                if kind[0] == "d" and v >= 1 << (8 * size - 1):
                    v -= 1 << 8 * size
                cells.append(str(v).rjust({1: 3 if kind[0] == "u" else 4, 2: 5 if kind[0] == "u" else 6, 4: 10 if kind[0] == "u" else 11}[size]))
        yield where(k) + "".join([" " + c for c in cells]) + "\n"
    if radix != "n":
        yield where(len(data)) + "\n"
    return 0
def t_paste(sh, argv, io):
    o, files = options("paste", argv[1:], "s", "d", {"--serial": "s", "--delimiters": "d"})
    d, bad = (_bashx.unescape(o["d"])[0].replace("\x00", "") if "d" in o else "\t"), [0]
    cols = [[l[:-1] if l.endswith("\n") else l for l in feed(sh, io, "paste", [f], bad)] for f in (files or ["-"])]
    if "s" in o:
        for c in cols:
            yield "".join([x + (d[k % len(d)] if d and k < len(c) - 1 else "") for k, x in enumerate(c)]) + "\n"
    else:
        for k in range(max([len(c) for c in cols] or [0])):
            yield "".join([(c[k] if k < len(c) else "") + (d[j % len(d)] if d and j < len(cols) - 1 else "") for j, c in enumerate(cols)]) + "\n"
    return 1 if bad[0] else 0
TABLE = {"comm": _tool(t_comm), "fold": _tool(t_fold), "expand": _tool(t_expand), "column": _tool(t_column), "shuf": _tool(t_shuf), "factor": _tool(t_factor), "od": _tool(t_od),
         "paste": _tool(t_paste), "cat": _tool(t_cat), "tac": _tool(t_tac), "head": _tool(t_head), "tail": _tool(t_tail), "wc": _tool(t_wc), "grep": _tool(t_grep), "egrep": _tool(t_grep), "fgrep": _tool(t_grep),
         "sort": _tool(t_sort), "uniq": _tool(t_uniq), "cut": _tool(t_cut), "tr": _tool(t_tr), "tee": _tool(t_tee), "rev": _tool(t_rev), "nl": _tool(t_nl), "seq": _tool(t_seq), "yes": _tool(t_yes),
         "xargs": _tool(t_xargs), "basename": _tool(t_basename), "dirname": _tool(t_dirname), "expr": _tool(t_expr), "date": _tool(t_date), "md5sum": _tool(_digest("md5")),
         "sha1sum": _tool(_digest("sha1")), "sha256sum": _tool(_digest("sha256")), "base64": _tool(t_base64), "xxd": _tool(t_xxd), "hexdump": _tool(t_xxd), "bc": _tool(t_bc),
         "less": _tool(t_cat), "more": _tool(t_cat)}
)py", nullptr},
    {"_toolf", kPi, R"py(
import os, re, time, _core, _linux
import _bashx
from _bashx import Failed, options, feed, whole, why, quote, worded, IO, Text
# Commands that work on files and folders.
def _tool(fn):
    def run(sh, argv, io):
        try:
            status = yield from fn(sh, argv, io)
        except Failed as e:
            io.err(e.text + "\n")
            status = e.status
        return status or 0
    return run
def _kind(mode):
    return {0o040000: "d", 0o020000: "c", 0o060000: "b", 0o100000: "-"}.get(mode & 0o170000, "-")
_DEVICES = {"null": (1, 3), "zero": (1, 5), "full": (1, 7), "random": (1, 8), "urandom": (1, 9), "tty": (5, 0), "console": (5, 1), "ptmx": (5, 2), "tty1": (4, 1), "i2c-1": (89, 1),
            "spidev0.0": (153, 0), "spidev0.1": (153, 1), "gpiochip0": (254, 0), "gpiomem": (234, 0), "ttyAMA0": (204, 64), "serial0": (204, 64), "mmcblk0": (179, 0), "mmcblk0p1": (179, 1),
            "mmcblk0p2": (179, 2), "stdin": (136, 0), "stdout": (136, 0), "stderr": (136, 0)}
def rights(mode):  # drwxr-xr-x
    out = _kind(mode)
    for shift in (6, 3, 0):
        bits = (mode >> shift) & 7
        out += ("r" if bits & 4 else "-") + ("w" if bits & 2 else "-") + ("x" if bits & 1 else "-")
    if mode & 0o1000:
        out = out[:-1] + ("t" if mode & 1 else "T")
    return out
def owner(uid):
    return "root" if uid == 0 else "pi" if uid == 1000 else str(uid)
def human(n, si=False):  # 4.0K, 1.2M
    if n < 1024:
        return str(n)
    for unit in "KMGT":
        n = n / 1024.0
        if n < 1024:
            break
    return ("%.1f" % (int(n * 10 + 0.999) / 10.0) if n < 10 else "%d" % int(n + 0.999)) + unit
def blocks(st):  # in units of 1024 bytes, as ls and du count
    kind = st.st_mode & 0o170000
    return 4 if kind == 0o040000 else (st.st_size + 4095) // 4096 * 4 if kind == 0o100000 else 0
def when(t):  # as ls -l writes it: the year instead of the time of day for what is older than half a year
    now = time.time()
    return time.strftime("%b %e %H:%M" if now - 15552000 < t <= now + 3600 else "%b %e  %Y", time.localtime(t))
def order(names):  # (for cp -r, rm -r, find and du, which take a folder's names as they lie there: here that is an order of its own)
    return sorted(names, key=lambda n: (n.lstrip(".").lower(), n))
def columns(names, width=80):  # several in a row, read downwards, as ls does it on a terminal
    if not names:
        return ""
    n = len(names)
    for cols in range(min(n, width // 3), 0, -1):
        rows = (n + cols - 1) // cols
        cols = (n + rows - 1) // rows
        wide = [max([len(x) for x in names[c * rows:(c + 1) * rows]]) + 2 for c in range(cols)]
        if sum(wide) - 2 <= width or cols == 1:
            break
    out = []
    for r in range(rows):
        row = ""
        for c in range(cols):
            k = c * rows + r
            if k < n:
                row += names[k].ljust(wide[c]) if k + rows < n else names[k]
        out.append(row.rstrip() + "\n")
    return "".join(out)
def t_ls(sh, argv, io):
    o, names = options("ls", argv[1:], "alhR1dtrSFAn", "", {"--all": "a", "--human-readable": "h", "--recursive": "R", "--directory": "d", "--reverse": "r", "--classify": "F", "--almost-all": "A",
                                                            "--color": "1x", "--numeric-uid-gid": "n"})
    if "1x" in o:
        o.pop("1x")
    long, status = "l" in o or "n" in o, 0
    names = names or ["."]
    def mark(name, st):
        return name + (("/" if _kind(st.st_mode) == "d" else "*" if st.st_mode & 0o111 and _kind(st.st_mode) == "-" else "") if "F" in o else "")
    def sort(rows):  # (name, stat)
        if "t" in o:
            rows = sorted(rows, key=lambda r: (-r[1].st_mtime, worded(sh, r[0])))
        elif "S" in o:
            rows = sorted(rows, key=lambda r: (-r[1].st_size, worded(sh, r[0])))
        else:
            rows = sorted(rows, key=lambda r: worded(sh, r[0]))
        return rows[::-1] if "r" in o else rows
    def show(rows, total):
        if not long:
            shown = [mark(n, st) for n, st in rows]
            return columns(shown, _linux.window()[0]) if io.out == 0 and "1" not in o else "".join([s + "\n" for s in shown])
        def size(st, n=""):
            if _kind(st.st_mode) in "cb":  # a device has two numbers instead of a size
                return "%d, %d" % _DEVICES.get(n.rsplit("/", 1)[-1], (1, 0))
            return human(st.st_size) if "h" in o else str(st.st_size)
        who = (lambda u: str(u)) if "n" in o else owner
        w1 = max([len(str(st.st_nlink)) for n, st in rows] + [1])
        w2 = max([len(who(st.st_uid)) for n, st in rows] + [1])
        w3 = max([len(size(st, n)) for n, st in rows] + [1])
        out = ["total %s\n" % (human(sum([blocks(st) for n, st in rows]) * 1024) if "h" in o else sum([blocks(st) for n, st in rows]))] if total else []
        for n, st in rows:
            out.append("%s %s %s %s %s %s %s\n" % (rights(st.st_mode), str(st.st_nlink).rjust(w1), who(st.st_uid).ljust(w2), who(st.st_gid).ljust(w2), size(st, n).rjust(w3), when(st.st_mtime), mark(n, st)))
        return "".join(out)
    files, folders = [], []
    for n in names:
        path = sh.path(n)
        try:
            st = os.stat(path)
        except OSError as e:
            io.err("ls: cannot access '%s': %s\n" % (n, why(e)))
            status = 2
            continue
        (folders if _kind(st.st_mode) == "d" and "d" not in o else files).append((n, st))
    if files:
        yield show(sort(files), False)
    first = not files
    todo = sort(folders)
    while todo:
        n, st = todo.pop(0)
        path = sh.path(n)
        try:
            inside = os.listdir(path)
        except OSError as e:
            io.err("ls: cannot open directory '%s': %s\n" % (n, why(e)))
            status = 2
            continue
        rows = []
        for x in inside:
            if x.startswith(".") and "a" not in o and "A" not in o:
                continue
            try:
                rows.append((x, os.stat(path.rstrip("/") + "/" + x)))
            except OSError:
                pass
        if "a" in o:
            rows += [(".", st), ("..", os.stat(os.path.dirname(path.rstrip("/")) or "/"))]
        rows = sort(rows)
        if len(names) > 1 or "R" in o:
            yield ("" if first else "\n") + n + ":\n"
        first = False
        yield show(rows, True)
        if "R" in o:
            todo = [(n.rstrip("/") + "/" + x, s) for x, s in rows if _kind(s.st_mode) == "d" and x not in (".", "..")] + todo
        _linux.costs(0.0004 + 0.00002 * len(rows))
    return status
def _copy(sh, src, dst, keep=False):  # one file, by its whole paths
    with open(src, "rb") as f:
        data = f.read()
    with open(dst, "wb") as f:
        f.write(data)
    mode = os.stat(src).st_mode & 0o7777
    if mode != 0o644 and (keep or mode & 0o111):
        try:
            os.chmod(dst, mode & (0o7777 if keep else 0o755))
        except OSError:
            pass
    _linux.costs(0.0003 + len(data) * 3e-8)
def _down(path):  # a folder and all that is in it: (whole path, is it a folder?), each folder before what it holds
    out = [(path, True)]
    for x in order(os.listdir(path)):
        p = path.rstrip("/") + "/" + x
        out += _down(p) if os.path.isdir(p) else [(p, False)]
    return out
def _tree(path):  # a folder and all that is in it: (whole path, is it a folder?), those inside before what holds them
    out = []
    for x in order(os.listdir(path)):
        p = path.rstrip("/") + "/" + x
        if os.path.isdir(p):
            out += _tree(p)
        else:
            out.append((p, False))
    out.append((path, True))
    return out
def t_cp(sh, argv, io):
    o, names = options("cp", argv[1:], "rRavfinpuT", "t", {"--recursive": "r", "--archive": "a", "--verbose": "v", "--force": "f", "--no-clobber": "n", "--preserve": "p", "--update": "u"})
    deep = "r" in o or "R" in o or "a" in o
    if len(names) < 2:
        raise Failed("cp: missing file operand\nTry 'cp --help' for more information." if not names else "cp: missing destination file operand after '%s'\nTry 'cp --help' for more information." % names[0], 1)
    target, into = names[-1], os.path.isdir(sh.path(names[-1]))
    if len(names) > 2 and not into:
        raise Failed("cp: target '%s': %s" % (target, "Not a directory" if os.path.exists(sh.path(target)) else "No such file or directory"), 1)
    status = 0
    for n in names[:-1]:
        src = sh.path(n)
        dst = sh.path(target).rstrip("/") + "/" + n.rstrip("/").rsplit("/", 1)[-1] if into else sh.path(target)
        try:
            if not os.path.exists(src):
                raise Failed("cp: cannot stat '%s': No such file or directory" % n, 1)
            if os.path.isdir(src):
                if not deep:
                    raise Failed("cp: -r not specified; omitting directory '%s'" % n, 1)
                if dst == src or dst.startswith(src.rstrip("/") + "/"):
                    raise Failed("cp: cannot copy a directory, '%s', into itself, '%s'" % (n, target), 1)
                for p, folder in _down(src):
                    q = dst + p[len(src):]
                    if folder:
                        if not os.path.isdir(q):
                            os.mkdir(q)
                    else:
                        _copy(sh, p, q, "a" in o or "p" in o)
                    if "v" in o:
                        yield "'%s' -> '%s'\n" % (sh.shown(p) if n.startswith("~") else n + p[len(src):], (target.rstrip("/") + "/" + n.rstrip("/").rsplit("/", 1)[-1] if into else target) + p[len(src):])
                continue
            if os.path.exists(dst):
                if os.path.realpath(dst) == os.path.realpath(src):
                    raise Failed("cp: '%s' and '%s' are the same file" % (n, target if not into else target.rstrip("/") + "/" + n.rsplit("/", 1)[-1]), 1)
                if "n" in o:
                    continue
            _copy(sh, src, dst, "a" in o or "p" in o)
            if "v" in o:
                yield "'%s' -> '%s'\n" % (n, target.rstrip("/") + "/" + n.rsplit("/", 1)[-1] if into else target)
        except Failed as e:
            io.err(e.text + "\n")
            status = 1
        except OSError as e:
            io.err("cp: cannot create regular file '%s': %s\n" % (target.rstrip("/") + "/" + n.rsplit("/", 1)[-1] if into else target, why(e)))
            status = 1
    return status
)py" R"py(def t_mv(sh, argv, io):
    o, names = options("mv", argv[1:], "vfinuT", "t", {"--verbose": "v", "--force": "f", "--no-clobber": "n"})
    if len(names) < 2:
        raise Failed("mv: missing file operand\nTry 'mv --help' for more information." if not names else "mv: missing destination file operand after '%s'\nTry 'mv --help' for more information." % names[0], 1)
    target, into = names[-1], os.path.isdir(sh.path(names[-1]))
    if len(names) > 2 and not into:
        raise Failed("mv: target '%s': %s" % (target, "Not a directory" if os.path.exists(sh.path(target)) else "No such file or directory"), 1)
    status = 0
    for n in names[:-1]:
        src = sh.path(n)
        shown = target.rstrip("/") + "/" + n.rstrip("/").rsplit("/", 1)[-1] if into else target
        dst = sh.path(shown)
        if not os.path.exists(src):
            io.err("mv: cannot stat '%s': No such file or directory\n" % n)
            status = 1
            continue
        if os.path.exists(dst) and "n" in o:
            continue
        if src == dst:
            io.err("mv: '%s' and '%s' are the same file\n" % (n, shown))
            status = 1
            continue
        try:
            if os.path.isdir(src) and (dst + "/").startswith(src.rstrip("/") + "/"):
                raise Failed("mv: cannot move '%s' to a subdirectory of itself, '%s'" % (n, shown), 1)
            if os.path.isdir(src) and os.path.isfile(dst):
                raise Failed("mv: cannot overwrite non-directory '%s' with directory '%s'" % (shown, n), 1)
            os.rename(src, dst)
            _linux.costs(0.0003)
            if "v" in o:
                yield "renamed '%s' -> '%s'\n" % (n, shown)
        except Failed as e:
            io.err(e.text + "\n")
            status = 1
        except OSError as e:
            io.err("mv: cannot move '%s' to '%s': %s\n" % (n, shown, why(e)))
            status = 1
    return status
def t_rm(sh, argv, io):
    o, names = options("rm", argv[1:], "rRfvdiI", "", {"--recursive": "r", "--force": "f", "--verbose": "v", "--dir": "d", "--no-preserve-root": "f"})
    deep = "r" in o or "R" in o
    if not names:
        if "f" in o:
            return 0
        raise Failed("rm: missing operand\nTry 'rm --help' for more information.", 1)
    status = 0
    for n in names:
        path = sh.path(n)
        if path in ("/", "/home", "/home/pi") or n in (".", ".."):
            io.err("rm: it is dangerous to operate recursively on '%s'\nrm: use --no-preserve-root to override this failsafe\n" % n if path == "/" else "rm: refusing to remove '.' or '..' directory: skipping '%s'\n" % n if n in (".", "..")
                   else "rm: cannot remove '%s': Device or resource busy\n" % n)
            status = 1
            continue
        try:
            if os.path.isdir(path):
                if not deep and "d" not in o:
                    raise Failed("rm: cannot remove '%s': Is a directory" % n, 1)
                for p, folder in (_tree(path) if deep else [(path, True)]):
                    if folder:
                        os.rmdir(p)
                    else:
                        os.remove(p)
                    if "v" in o:
                        yield "removed %s'%s'\n" % ("directory " if folder else "", n + p[len(path):])
                    _linux.costs(0.0002)
            elif os.path.exists(path):
                os.remove(path)
                _linux.costs(0.0002)
                if "v" in o:
                    yield "removed '%s'\n" % n
            elif "f" not in o:
                raise Failed("rm: cannot remove '%s': No such file or directory" % n, 1)
        except Failed as e:
            io.err(e.text + "\n")
            status = 1
        except OSError as e:
            io.err("rm: cannot remove '%s': %s\n" % (n, why(e)))
            status = 1
    return status
def t_mkdir(sh, argv, io):
    o, names = options("mkdir", argv[1:], "pv", "m", {"--parents": "p", "--verbose": "v", "--mode": "m"})
    if not names:
        raise Failed("mkdir: missing operand\nTry 'mkdir --help' for more information.", 1)
    status = 0
    for n in names:
        path = sh.path(n)
        try:
            if "p" in o:
                if os.path.exists(path) and not os.path.isdir(path):
                    raise FileExistsError("[Errno 17] File exists")
                made = not os.path.isdir(path)
                os.makedirs(path, exist_ok=True)
            else:
                made = True
                os.mkdir(path)
            if "m" in o:
                os.chmod(path, int(o["m"], 8))
            if "v" in o and made:
                yield "mkdir: created directory '%s'\n" % n
            _linux.costs(0.0003)
        except OSError as e:
            io.err("mkdir: cannot create directory \u2018%s\u2019: %s\n" % (n, why(e)))
            status = 1
    return status
def t_rmdir(sh, argv, io):
    o, names = options("rmdir", argv[1:], "pv", "", {"--parents": "p", "--verbose": "v", "--ignore-fail-on-non-empty": "i"})
    if not names:
        raise Failed("rmdir: missing operand\nTry 'rmdir --help' for more information.", 1)
    status = 0
    for n in names:
        try:
            os.rmdir(sh.path(n))
        except OSError as e:
            if not ("i" in o and "not empty" in why(e)):
                io.err("rmdir: failed to remove '%s': %s\n" % (n, why(e)))
                status = 1
    if False:
        yield ""
    return status
def t_touch(sh, argv, io):
    o, names = options("touch", argv[1:], "acm", "dtr", {"--no-create": "c", "--date": "d", "--reference": "r"})
    if not names:
        raise Failed("touch: missing file operand\nTry 'touch --help' for more information.", 1)
    status, at = 0, None
    if "d" in o:  # touch -d '2025-06-01 10:00'
        at = _bashx.when(o["d"], time.time())
    elif "t" in o:  # touch -t 202506011000.30
        m = re.fullmatch(r"(\d{2}|\d{4})?(\d\d)(\d\d)(\d\d)(\d\d)(?:\.(\d\d))?", o["t"])
        if m:
            year = m.group(1)
            y = time.gmtime()[0] if year is None else int(year) if len(year) == 4 else (2000 if int(year) < 69 else 1900) + int(year)
            at = _bashx.stamp(y, int(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5)), int(m.group(6) or 0))
    if at is None and ("d" in o or "t" in o):
        raise Failed("touch: invalid date format \u2018%s\u2019" % o.get("d", o.get("t")), 1)
    for n in names:
        path = sh.path(n)
        try:
            if not os.path.exists(path):
                if "c" in o:
                    continue
                open(path, "x").close()
                if at is not None:
                    os.utime(path, (at, at))
            elif "r" in o:
                t = os.stat(sh.path(o["r"])).st_mtime
                os.utime(path, (t, t))
            elif at is not None:
                os.utime(path, (at, at))
            else:
                os.utime(path)
        except OSError as e:
            io.err("touch: cannot touch '%s': %s\n" % (n, why(e)))
            status = 1
    if False:
        yield ""
    return status
def _mode(spec, old, folder):  # 755, u+x, go-w, a=r, +x: the new rights, or None if it says nothing that chmod knows
    if re.fullmatch(r"[0-7]{1,4}", spec):
        return int(spec, 8)
    new = old
    for part in spec.split(","):
        m = re.fullmatch(r"([ugoa]*)([-+=])([rwxXst]*)", part)
        if not m:
            return None
        who, op, what = m.group(1), m.group(2), m.group(3)
        everyone = who == "" or "a" in who
        bits = 0
        for c in what:
            bits |= {"r": 4, "w": 2, "x": 1}.get(c, 0)
            if c == "X" and (folder or old & 0o111):
                bits |= 1
        mask = 0
        for w in ("ugo" if everyone else who):
            mask |= bits << {"u": 6, "g": 3, "o": 0}[w]
        if who == "" and op == "+":  # without a letter the umask counts: the group and the others are not given the right to write
            mask &= ~0o022
        sticky = 0o1000 if "t" in what else 0
        if op == "+":
            new |= mask | sticky
        elif op == "-":
            new &= ~(mask | sticky)
        else:
            keep = 0
            for w in ("ugo" if everyone else who):
                keep |= 7 << {"u": 6, "g": 3, "o": 0}[w]
            new = (new & ~keep) | mask
    return new
def t_chmod(sh, argv, io):
    args = argv[1:]
    deep = verbose = False
    while args and args[0] in ("-R", "--recursive", "-v", "--verbose", "-c", "--changes", "-f"):
        deep, verbose = deep or args[0] in ("-R", "--recursive"), verbose or args[0] in ("-v", "--verbose")
        args = args[1:]
    if len(args) < 2:
        raise Failed("chmod: missing operand%s\nTry 'chmod --help' for more information." % (" after \u2018%s\u2019" % args[0] if args else ""), 1)
    status = 0
    for n in args[1:]:
        path = sh.path(n)
        try:
            for p, folder in (_tree(path) if deep and os.path.isdir(path) else [(path, os.path.isdir(path))]):
                old = os.stat(p).st_mode & 0o7777
                new = _mode(args[0], old, folder)
                if new is None:
                    raise Failed("chmod: invalid mode: \u2018%s\u2019\nTry 'chmod --help' for more information." % args[0], 1)
                os.chmod(p, new)
                if verbose:
                    yield "mode of '%s' %s %04o (%s)%s\n" % (n + p[len(path):], "retained as" if new == old else "changed from %04o (%s) to" % (old, rights(old)[1:]), new, rights(new)[1:], "")
        except OSError as e:
            io.err("chmod: %s '%s': %s\n" % ("cannot access" if "No such" in why(e) else "changing permissions of", n, why(e)))
            status = 1
    return status
)py" R"py(def t_chown(sh, argv, io):
    args = [a for a in argv[1:] if not a.startswith("-")]
    if len(args) < 2:
        raise Failed("%s: missing operand%s\nTry '%s --help' for more information." % (argv[0], " after \u2018%s\u2019" % args[0] if args else "", argv[0]), 1)
    status = 0
    for n in args[1:]:
        if not os.path.exists(sh.path(n)):
            io.err("%s: cannot access '%s': No such file or directory\n" % (argv[0], n))
            status = 1
        elif not sh.root:
            io.err("%s: changing %s of '%s': Operation not permitted\n" % (argv[0], "group" if argv[0] == "chgrp" else "ownership", n))
            status = 1
    if False:
        yield ""
    return status  # (in the lab a file belongs to whoever its place belongs to)
def _what(path, st):
    k = _kind(st.st_mode)
    if k == "d":
        return "directory"
    if k == "c":
        return "character special file"
    return "regular empty file" if st.st_size == 0 else "regular file"
def t_stat(sh, argv, io):
    o, names = options("stat", argv[1:], "Ltf", "c", {"--format": "c", "--printf": "c", "--terse": "t", "--dereference": "L"})
    if not names:
        raise Failed("stat: missing operand\nTry 'stat --help' for more information.", 1)
    status = 0
    for n in names:
        try:
            st = os.stat(sh.path(n))
        except OSError as e:
            io.err("stat: cannot statx '%s': %s\n" % (n, why(e)))
            status = 1
            continue
        full = lambda t: time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(t)) + ".%09d +0000" % int((t % 1) * 1e9)
        if "c" in o:
            f = _bashx.unescape(o["c"])[0] if "\\" in o["c"] else o["c"]
            for a, b in (("%n", n), ("%s", str(st.st_size)), ("%a", "%o" % (st.st_mode & 0o7777)), ("%A", rights(st.st_mode)), ("%U", owner(st.st_uid)), ("%G", owner(st.st_gid)), ("%u", str(st.st_uid)),
                         ("%g", str(st.st_gid)), ("%Y", str(int(st.st_mtime))), ("%X", str(int(st.st_atime))), ("%Z", str(int(st.st_ctime))), ("%y", full(st.st_mtime)), ("%x", full(st.st_atime)),
                         ("%z", full(st.st_ctime)), ("%F", _what(n, st)), ("%i", str(st.st_ino)), ("%h", str(st.st_nlink)), ("%b", str(blocks(st) * 2)), ("%B", "512"), ("%%", "%")):
                f = f.replace(a, b)
            yield f + ("" if "\\" in o["c"] else "\n")
            continue
        yield "  File: %s\n  Size: %-10d\tBlocks: %-10d IO Block: 4096   %s\nDevice: %d,%d\tInode: %-11d Links: %d\nAccess: (%04o/%s)  Uid: (%5d/%8s)   Gid: (%5d/%8s)\nAccess: %s\nModify: %s\nChange: %s\n Birth: -\n" % (
            n, st.st_size, blocks(st) * 2, _what(n, st), st.st_dev >> 8, st.st_dev & 255, st.st_ino, st.st_nlink, st.st_mode & 0o7777, rights(st.st_mode), st.st_uid, owner(st.st_uid), st.st_gid, owner(st.st_gid),
            full(st.st_atime), full(st.st_mtime), full(st.st_ctime))
    return status
def t_find(sh, argv, io):
    args, roots = argv[1:], []
    while args and not args[0].startswith("-") and args[0] not in ("(", ")", "!"):
        roots.append(args.pop(0))
    tests, acts, most, least, i = [], [], 1 << 30, 0, 0
    def need(k):
        if k >= len(args):
            raise Failed("find: missing argument to `%s'" % args[k - 1], 1)
        return args[k]
    negate = False
    while i < len(args):
        a = args[i]
        if a in ("-name", "-iname", "-path", "-wholename"):
            rx = re.compile(_glob(need(i + 1)), re.I if a == "-iname" else 0)
            tests.append((negate, (lambda rx, whole: lambda p, name, st: rx.fullmatch(p if whole else name) is not None)(rx, a in ("-path", "-wholename"))))
            i += 2
        elif a == "-type":
            tests.append((negate, (lambda k: lambda p, name, st: _kind(st.st_mode) == {"f": "-", "d": "d", "c": "c"}.get(k, "?"))(need(i + 1))))
            i += 2
        elif a == "-maxdepth":
            most, i = whole("find", need(i + 1)), i + 2
            continue
        elif a == "-mindepth":
            least, i = whole("find", need(i + 1)), i + 2
            continue
        elif a == "-size":
            m = re.fullmatch(r"([-+]?)(\d+)([ckMGb]?)", need(i + 1))
            if not m:
                raise Failed("find: invalid argument `%s' to `-size'" % args[i + 1], 1)
            unit = {"c": 1, "k": 1024, "M": 1 << 20, "G": 1 << 30, "b": 512, "": 512}[m.group(3)]
            tests.append((negate, (lambda sign, n, unit: lambda p, name, st: (lambda k: k > n if sign == "+" else k < n if sign == "-" else k == n)((st.st_size + unit - 1) // unit))(m.group(1), int(m.group(2)), unit)))
            i += 2
        elif a in ("-newer", "-mmin", "-mtime"):
            if a == "-newer":
                try:
                    ref = os.stat(sh.path(need(i + 1))).st_mtime
                except OSError as e:
                    raise Failed("find: \u2018%s\u2019: %s" % (args[i + 1], why(e)), 1)
                tests.append((negate, (lambda ref: lambda p, name, st: st.st_mtime > ref)(ref)))
            else:
                m = re.fullmatch(r"([-+]?)(\d+)", need(i + 1))
                if not m:
                    raise Failed("find: invalid argument `%s' to `%s'" % (args[i + 1], a), 1)
                unit = 60.0 if a == "-mmin" else 86400.0
                tests.append((negate, (lambda sign, n, unit: lambda p, name, st: (lambda k: k > n if sign == "+" else k < n if sign == "-" else k == n)(int((time.time() - st.st_mtime) / unit)))(m.group(1), int(m.group(2)), unit)))
            i += 2
        elif a == "-empty":
            tests.append((negate, lambda p, name, st: st.st_size == 0 if _kind(st.st_mode) == "-" else _kind(st.st_mode) == "d" and not os.listdir(p)))
            i += 1
        elif a in ("-executable", "-readable", "-writable"):
            tests.append((negate, (lambda how: lambda p, name, st: os.access(p, how))({"-executable": 1, "-readable": 4, "-writable": 2}[a])))
            i += 1
        elif a in ("-not", "!"):
            negate = True
            i += 1
            continue
        elif a in ("-a", "-and"):
            i += 1
            continue
        elif a in ("-print", "-print0", "-delete", "-ls", "-quit"):
            acts.append((a,))
            i += 1
        elif a in ("-exec", "-execdir"):
            j = i + 1
            while j < len(args) and args[j] not in (";", "+"):
                j += 1
            if j >= len(args):
                raise Failed("find: missing argument to `%s'" % a, 1)
            acts.append(("-exec", args[i + 1:j], args[j]))
            i = j + 1
        else:
            raise Failed("find: unknown predicate `%s'" % a, 1)
        negate = False
    acts = acts or [("-print",)]
    status, batch = 0, []
    below = IO(Text(""), io.out, io.err, io.errfd, io.joined)
    for root in (roots or ["."]):
        top = sh.path(root)
        if not os.path.exists(top):
            io.err("find: \u2018%s\u2019: No such file or directory\n" % root)
            status = 1
            continue
        todo = [(top, root, 0)]
        while todo:
            path, shown, depth = todo.pop(0)
            try:
                st = os.stat(path)
            except OSError:
                continue
            folder = _kind(st.st_mode) == "d"
            inside = []
            if folder and depth < most:
                try:
                    inside = [(path.rstrip("/") + "/" + x, shown.rstrip("/") + "/" + x, depth + 1) for x in order(os.listdir(path))]
                except OSError as e:
                    io.err("find: \u2018%s\u2019: %s\n" % (shown, why(e)))
                    status = 1
            deletes = [a for a in acts if a[0] == "-delete"]
            if not deletes:
                todo = inside + todo
            name = shown.rstrip("/").rsplit("/", 1)[-1] if shown.rstrip("/") else "/"
            if depth >= least and all([bool(t(shown, name, st)) != neg for neg, t in tests]):
                for act in acts:
                    if act[0] == "-print":
                        yield shown + "\n"
                    elif act[0] == "-print0":
                        yield shown + "\0"
                    elif act[0] == "-ls":
                        yield "%9d %6d %s %3d %-8s %-8s %8d %s %s\n" % (st.st_ino, blocks(st), rights(st.st_mode), st.st_nlink, owner(st.st_uid), owner(st.st_gid), st.st_size, when(st.st_mtime), shown)
                    elif act[0] == "-delete":
                        try:
                            if folder:
                                for p, f in _tree(path):
                                    os.rmdir(p) if f else os.remove(p)
                            else:
                                os.remove(path)
                        except OSError as e:
                            io.err("find: cannot delete \u2018%s\u2019: %s\n" % (shown, why(e)))
                            status = 1
                    elif act[0] == "-quit":
                        return status
                    elif act[2] == "+":
                        batch.append((act[1], shown))
                    else:
                        s = yield from sh.call([w.replace("{}", shown) for w in act[1]], below)
                        status = 1 if s else status
            elif deletes:
                todo = inside + todo
            _linux.costs(0.00005)
    while batch:
        cmd = batch[0][0]
        s = yield from sh.call([w for w in cmd if w != "{}"] + [p for c, p in batch if c is cmd], below)
        status = 1 if s else status
        batch = [b for b in batch if b[0] is not cmd]
    return status
)py" R"py(def _glob(p):  # a pattern with * ? [..] as find takes it: it counts for a whole name, a dot at its front included
    out, i = "", 0
    while i < len(p):
        c = p[i]
        if c == "*":
            out += ".*"
        elif c == "?":
            out += "."
        elif c == "[":
            j = p.find("]", i + 2)
            if j < 0:
                out += "\\["
            else:
                out += "[" + ("^" if p[i + 1] in "!^" else "") + p[i + 1 + (p[i + 1] in "!^"):j].replace("\\", "\\\\") + "]"
                i = j
        elif c == "\\" and i + 1 < len(p):
            out += re.escape(p[i + 1])
            i += 1
        else:
            out += re.escape(c)
        i += 1
    return out
def _sized(path):  # (the blocks of all that is in it, [(blocks, whole path, is it a folder?)] inside first)
    rows, total = [], 0
    try:
        st = os.stat(path)
    except OSError:
        return 0, []
    if _kind(st.st_mode) == "d":
        total = 4
        try:
            inside = order(os.listdir(path))
        except OSError:
            inside = []
        for x in inside:
            n, more = _sized(path.rstrip("/") + "/" + x)
            total += n
            rows += more
        rows.append((total, path, True))
    else:
        total = blocks(st)
        rows.append((total, path, False))
    return total, rows
def t_du(sh, argv, io):
    o, names = options("du", argv[1:], "shackb", "d", {"--summarize": "s", "--human-readable": "h", "--all": "a", "--total": "c", "--max-depth": "d", "--bytes": "b"})
    grand, status = 0, 0
    for n in (names or ["."]):
        path = sh.path(n)
        if not os.path.exists(path):
            io.err("du: cannot access '%s': No such file or directory\n" % n)
            status = 1
            continue
        total, rows = _sized(path)
        grand += total
        most = 0 if "s" in o else whole("du", o["d"]) if "d" in o else 1 << 30
        for size, p, folder in rows:
            rest = p[len(path):]
            if (folder or "a" in o or p == path) and rest.count("/") <= most:
                yield "%s\t%s\n" % (human(size * 1024) if "h" in o else size, n.rstrip("/") + rest if n != "/" else "/" + rest.lstrip("/"))
        _linux.costs(0.0003 + 0.00003 * len(rows))
    if "c" in o:
        yield "%s\ttotal\n" % (human(grand * 1024) if "h" in o else grand)
    return status
def t_df(sh, argv, io):
    o, names = options("df", argv[1:], "hkTaP", "", {"--human-readable": "h"})
    used = 5843720 + _sized("/home/pi")[0] + _sized("/tmp")[0]
    rows = [("/dev/mmcblk0p2", "ext4", 30358792, used, "/"), ("devtmpfs", "devtmpfs", 1672660, 0, "/dev"), ("tmpfs", "tmpfs", 1942528, 0, "/dev/shm"), ("tmpfs", "tmpfs", 777012, 1260, "/run"),
            ("tmpfs", "tmpfs", 5120, 12, "/run/lock"), ("/dev/mmcblk0p1", "vfat", 522232, 67984, "/boot/firmware"), ("tmpfs", "tmpfs", 388504, 0, "/run/user/1000")]
    if names:
        rows = rows[:1] if not [1 for n in names if sh.path(n).startswith("/boot")] else [rows[5]]
    size = (lambda k: human(k * 1024)) if "h" in o else str
    out = [("Filesystem",) + (("Type",) if "T" in o else ()) + (("Size", "Used", "Avail") if "h" in o else ("1K-blocks", "Used", "Available")) + ("Use%", "Mounted on")]
    for name, kind, all_, use, at in rows:
        free = int((all_ - use) * (0.957 if kind == "ext4" else 1))
        out.append((name,) + ((kind,) if "T" in o else ()) + (size(all_), size(use), size(free), "%d%%" % (0 if use == 0 else min(100, use * 100 // (use + free) + 1)), at))
    wide = [max([len(r[k]) for r in out]) for k in range(len(out[0]))]
    first = 2 if "T" in o else 1
    if "h" in o:
        for k in range(first, first + 3):
            wide[k] = max(wide[k], 5)
    for r in out:
        yield " ".join([r[k].ljust(wide[k]) if k == 0 or k == len(r) - 1 or ("T" in o and k == 1) else r[k].rjust(wide[k]) for k in range(len(r))]).rstrip() + "\n"
    return 0
def t_file(sh, argv, io):
    names = [a for a in argv[1:] if not a.startswith("-")]
    if not names:
        raise Failed("Usage: file [-bcCdEhikLlNnprsSvzZ0] [--apple] [--extension] [--mime-encoding]\n            [--mime-type] [-e <testname>] [-F <separator>]  [-f <namefile>]\n            [-m <magicfiles>] [-P <parameter=value>] [--exclude-quiet]\n            <file> ...", 1)
    wide = max([len(n) for n in names]) + 1
    for n in names:
        path = sh.path(n)
        try:
            st = os.stat(path)
            if _kind(st.st_mode) == "d":
                what = "directory"
            elif _kind(st.st_mode) == "c":
                what = "character special"
            elif st.st_size == 0:
                what = "empty"
            else:
                data = open(path, "rb").read(4096)
                try:
                    text = data.decode()
                    first = text.split("\n", 1)[0]
                    what = ("Python script, ASCII text executable" if first.startswith("#!") and "python" in first else "Bourne-Again shell script, ASCII text executable" if first.startswith("#!") and "bash" in first
                            else "POSIX shell script, ASCII text executable" if first.startswith("#!") else "Python script, ASCII text executable" if n.endswith(".py")
                            else "JSON text data" if text.lstrip()[:1] in "{[" and n.endswith(".json") else "CSV text" if n.endswith(".csv") else "ASCII text" if all([ord(c) < 128 for c in text]) else "Unicode text, UTF-8 text")
                except UnicodeDecodeError:
                    what = ("PNG image data" if data[:4] == b"\x89PNG" else "JPEG image data" if data[:2] == b"\xff\xd8" else "PC bitmap, Windows 3.x format" if data[:2] == b"BM" else "data")
        except OSError as e:
            what = "cannot open `%s' (%s)" % (n, why(e))
        yield "%s %s\n" % ((n + ":").ljust(wide), what)
    return 0
def t_realpath(sh, argv, io):
    names = [a for a in argv[1:] if not a.startswith("-")]
    if not names:
        raise Failed("%s: missing operand\nTry '%s --help' for more information." % (argv[0], argv[0]), 1)
    status = 0
    for n in names:
        p = os.path.normpath(sh.path(n))
        if argv[0] == "realpath" and not os.path.exists(os.path.dirname(p) or "/"):
            io.err("realpath: %s: No such file or directory\n" % n)
            status = 1
        else:
            yield p + "\n"
    return status
def t_mktemp(sh, argv, io):
    o, names = options("mktemp", argv[1:], "dqu", "p", {"--directory": "d", "--tmpdir": "p"})
    shape = names[0] if names else "tmp.XXXXXXXXXX"
    if "XXX" not in shape:
        raise Failed("mktemp: too few X's in template \u2018%s\u2019" % shape, 1)
    import random
    tail = len(shape) - len(shape.rstrip("X"))
    name = shape.rstrip("X") + "".join([random.choice("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") for _ in range(tail)])
    path = sh.path(name) if names and "/" in shape else (o.get("p") or "/tmp").rstrip("/") + "/" + name if not names or "p" in o else sh.path(name)
    try:
        if "u" not in o:
            os.mkdir(path) if "d" in o else open(path, "x").close()
            os.chmod(path, 0o700 if "d" in o else 0o600)
    except OSError as e:
        raise Failed("mktemp: failed to create %s via template \u2018%s\u2019: %s" % ("directory" if "d" in o else "file", shape, why(e)), 1)
    yield path + "\n"
    return 0
def _lines(sh, name, tool):
    try:
        return sh.slurp(sh.path(name)).splitlines(True)
    except UnicodeDecodeError:
        raise Failed("Binary files differ" if tool == "diff" else "%s: %s: binary file" % (tool, name), 2)
    except OSError as e:
        raise Failed("%s: %s: %s" % (tool, name, why(e)), 2)
def _same(a, b):  # which lines of a and b belong together: [(i, j)], by the longest row of lines that both have
    if len(a) * len(b) > 4000000:
        raise Failed("diff: (the lab's diff takes files of up to about 2000 lines)", 2)
    n, m = len(a), len(b)
    rows = [[0] * (m + 1) for _ in range(n + 1)]
    for i in range(n - 1, -1, -1):
        row, below, x = rows[i], rows[i + 1], a[i]
        for j in range(m - 1, -1, -1):
            row[j] = below[j + 1] + 1 if x == b[j] else (below[j] if below[j] >= row[j + 1] else row[j + 1])
    out, i, j = [], 0, 0
    while i < n and j < m:
        if a[i] == b[j]:
            out.append((i, j))
            i, j = i + 1, j + 1
        elif rows[i + 1][j] >= rows[i][j + 1]:
            i += 1
        else:
            j += 1
    _linux.costs(2e-8 * n * m)
    return out
def t_diff(sh, argv, io):
    o, names = options("diff", argv[1:], "uqsrNiwbB", "U", {"--unified": "u", "--brief": "q", "--report-identical-files": "s", "--ignore-case": "i", "--ignore-all-space": "w"})
    if len(names) != 2:
        raise Failed("diff: missing operand after '%s'\ndiff: Try 'diff --help' for more information." % (names[-1] if names else "diff"), 2)
    a, b = _lines(sh, names[0], "diff"), _lines(sh, names[1], "diff")
    key = lambda s: ("".join(s.split()) if "w" in o else " ".join(s.split()) if "b" in o else s.rstrip("\n")).lower() if "i" in o else ("".join(s.split()) if "w" in o else " ".join(s.split()) if "b" in o else s.rstrip("\n"))
    ka, kb = [key(s) for s in a], [key(s) for s in b]
    if ka == kb:
        if "s" in o:
            yield "Files %s and %s are identical\n" % (names[0], names[1])
        return 0
    if "q" in o:
        yield "Files %s and %s differ\n" % (names[0], names[1])
        return 1
    pairs = _same(ka, kb) + [(len(a), len(b))]
    hunks, i, j = [], 0, 0  # (first of a, so many, first of b, so many)
    for x, y in pairs:
        if x > i or y > j:
            hunks.append((i, x - i, j, y - j))
        i, j = x + 1, y + 1
    end = lambda s: s if s.endswith("\n") else s + "\n\\ No newline at end of file\n"
    if "u" in o or "U" in o:
        around = whole("diff", o["U"]) if "U" in o else 3
        stamp = lambda n: time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(os.stat(sh.path(n)).st_mtime)) + ".000000000 +0000"
        yield "--- %s\t%s\n+++ %s\t%s\n" % (names[0], stamp(names[0]), names[1], stamp(names[1]))
        groups = []
        for h in hunks:
            if groups and h[0] - (groups[-1][-1][0] + groups[-1][-1][1]) <= 2 * around:
                groups[-1].append(h)
            else:
                groups.append([h])
        for g in groups:
            a0, b0 = max(0, g[0][0] - around), max(0, g[0][2] - around)
            a1, b1 = min(len(a), g[-1][0] + g[-1][1] + around), min(len(b), g[-1][2] + g[-1][3] + around)
            span = lambda first, n: "%d" % (first + 1) if n == 1 else "%d,%d" % (first + (1 if n else 0), n)
            out = ["@@ -%s +%s @@\n" % (span(a0, a1 - a0), span(b0, b1 - b0))]
            at = a0
            for h in g:
                out += [" " + end(s) for s in a[at:h[0]]] + ["-" + end(s) for s in a[h[0]:h[0] + h[1]]] + ["+" + end(s) for s in b[h[2]:h[2] + h[3]]]
                at = h[0] + h[1]
            out += [" " + end(s) for s in a[at:a1]]
            yield "".join(out)
        return 1
    for ai, an, bi, bn in hunks:
        rng = lambda first, n: "%d" % (first + (1 if n else 0)) if n <= 1 else "%d,%d" % (first + 1, first + n)
        out = [rng(ai, an) + ("c" if an and bn else "d" if an else "a") + rng(bi, bn) + "\n"]
        out += ["< " + end(s) for s in a[ai:ai + an]] + (["---\n"] if an and bn else []) + ["> " + end(s) for s in b[bi:bi + bn]]
        yield "".join(out)
    return 1
)py" R"py(def t_cmp(sh, argv, io):
    o, names = options("cmp", argv[1:], "sl", "n", {"--silent": "s", "--quiet": "s"})
    if len(names) != 2:
        raise Failed("cmp: missing operand after '%s'\ncmp: Try 'cmp --help' for more information." % (names[-1] if names else "cmp"), 2)
    data = []
    for n in names:
        try:
            data.append(open(sh.path(n), "rb").read())
        except OSError as e:
            raise Failed("cmp: %s: %s" % (n, why(e)), 2)
    a, b = data
    if a == b:
        return 0
    k = 0
    while k < len(a) and k < len(b) and a[k] == b[k]:
        k += 1
    if "s" not in o:
        if k >= len(a) or k >= len(b):
            io.err("cmp: EOF on %s after byte %d\n" % (names[0] if k >= len(a) else names[1], k))
        else:
            yield "%s %s differ: byte %d, line %d\n" % (names[0], names[1], k + 1, a[:k].count(b"\n") + 1)
    return 1
def t_ln(sh, argv, io):
    io.err("ln: (the lab's files have no links: copy the file with cp instead)\n")
    if False:
        yield ""
    return 1
def t_truncate(sh, argv, io):
    o, names = options("truncate", argv[1:], "c", "s", {"--size": "s", "--no-create": "c"})
    if "s" not in o or not names:
        raise Failed("truncate: you must specify either \u2018--size\u2019 or \u2018--reference\u2019\nTry 'truncate --help' for more information.", 1)
    m = re.fullmatch(r"(\d+)([KMG]?)", o["s"])
    if not m:
        raise Failed("truncate: Invalid number: \u2018%s\u2019" % o["s"], 1)
    size = int(m.group(1)) * {"": 1, "K": 1024, "M": 1 << 20, "G": 1 << 30}[m.group(2)]
    status = 0
    for n in names:
        path = sh.path(n)
        try:
            data = open(path, "rb").read() if os.path.exists(path) else b""
            with open(path, "wb") as f:
                f.write(data[:size] + bytes(max(0, size - len(data))))
        except OSError as e:
            io.err("truncate: cannot open '%s' for writing: %s\n" % (n, why(e)))
            status = 1
    if False:
        yield ""
    return status
TABLE = {"ls": _tool(t_ls), "dir": _tool(t_ls), "cp": _tool(t_cp), "mv": _tool(t_mv), "rm": _tool(t_rm), "mkdir": _tool(t_mkdir), "rmdir": _tool(t_rmdir), "touch": _tool(t_touch), "chmod": _tool(t_chmod),
         "chown": _tool(t_chown), "chgrp": _tool(t_chown), "stat": _tool(t_stat), "find": _tool(t_find), "du": _tool(t_du), "df": _tool(t_df), "file": _tool(t_file), "realpath": _tool(t_realpath),
         "readlink": _tool(t_realpath), "mktemp": _tool(t_mktemp), "diff": _tool(t_diff), "cmp": _tool(t_cmp), "ln": _tool(t_ln), "truncate": _tool(t_truncate)}
)py", nullptr},
    {"_tooly", kPi, R"py(
import os, re, time, _core, _linux
import _bashx
from _bashx import Failed, options, whole, why, quote, IO, Text
# Commands that tell about the system and about what runs on it.
def _tool(fn):
    def run(sh, argv, io):
        try:
            status = yield from fn(sh, argv, io)
        except Failed as e:
            io.err(e.text + "\n")
            status = e.status
        return status or 0
    return run
def _told(path):
    try:
        f = open(path)
        try:
            return f.read()
        finally:
            f.close()
    except OSError:
        return ""
def kernel():  # 6.12.47+rpt-rpi-v8
    m = re.match(r"Linux version (\S+)", _told("/proc/version"))
    return m.group(1) if m else "6.12.47+rpt-rpi-v8"
def host():
    return _told("/etc/hostname").strip() or "raspberrypi"
def memory():  # kB, by the names of /proc/meminfo
    out = {}
    for line in _told("/proc/meminfo").splitlines():
        m = re.match(r"(\w+):\s+(\d+)", line)
        if m:
            out[m.group(1)] = int(m.group(2))
    return out
def up():  # s since the system started
    try:
        return float(_told("/proc/uptime").split()[0])
    except (ValueError, IndexError):
        return 0.0
def loads():
    return (_told("/proc/loadavg").split() + ["0.00"] * 5)[:5]
def _since(s):  # as uptime says it
    days, rest = int(s // 86400), int(s % 86400)
    text = "%d day%s, " % (days, "" if days == 1 else "s") if days else ""
    return text + ("%2d:%02d" % (rest // 3600, rest % 3600 // 60) if rest >= 3600 else "%d min" % (rest // 60))
def t_uptime(sh, argv, io):
    if "-s" in argv[1:]:
        yield time.strftime("%Y-%m-%d %H:%M:%S\n", time.localtime(time.time() - up()))
    elif "-p" in argv[1:]:
        s = int(up())
        yield "up " + (", ".join([x for x in ["%d hour%s" % (s // 3600, "" if s // 3600 == 1 else "s") if s >= 3600 else "", "%d minute%s" % (s % 3600 // 60, "" if s % 3600 // 60 == 1 else "s")] if x])) + "\n"
    else:
        l = loads()
        yield " %s up %s,  1 user,  load average: %s, %s, %s\n" % (time.strftime("%H:%M:%S"), _since(up()), l[0], l[1], l[2])
    return 0
def t_uname(sh, argv, io):
    o, names = options("uname", argv[1:], "asnrvmpio", "", {"--all": "a", "--kernel-name": "s", "--nodename": "n", "--kernel-release": "r", "--kernel-version": "v", "--machine": "m", "--operating-system": "o"})
    parts = [("s", "Linux"), ("n", host()), ("r", kernel()), ("v", "#1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16)"), ("m", "aarch64"), ("o", "GNU/Linux")]
    if names:
        raise Failed("uname: extra operand \u2018%s\u2019\nTry 'uname --help' for more information." % names[0], 1)
    yield " ".join([v for k, v in parts if "a" in o or k in o or (k == "s" and not o)]) + "\n"
    return 0
def _address():
    try:
        import _net
        return _net.about()[0] if _net.link() == 4 else None
    except Exception:
        return None
def t_hostname(sh, argv, io):
    args = argv[1:]
    if "-I" in args or "--all-ip-addresses" in args or "-i" in args:
        at = _address()
        yield (at + " \n" if at else "\n") if "-i" not in args else "127.0.1.1\n"
    elif args and not args[0].startswith("-"):
        if not sh.root:
            raise Failed("hostname: you must be root to change the host name", 1)
        f = open("/etc/hostname", "w")
        f.write(args[0] + "\n")
        f.close()
    else:
        yield host() + "\n"
    return 0
_GROUPS = [(1000, "pi"), (4, "adm"), (20, "dialout"), (24, "cdrom"), (27, "sudo"), (29, "audio"), (44, "video"), (46, "plugdev"), (60, "games"), (100, "users"), (102, "input"), (105, "render"),
           (106, "netdev"), (993, "gpio"), (994, "i2c"), (995, "spi")]
def t_whoami(sh, argv, io):
    yield "root\n" if sh.root else "pi\n"
    return 0
def t_id(sh, argv, io):
    o, names = options("id", argv[1:], "ugGnr", "", {"--user": "u", "--group": "g", "--groups": "G", "--name": "n"})
    root = sh.root if not names else names[0] == "root"
    if names and names[0] not in ("pi", "root"):
        raise Failed("id: \u2018%s\u2019: no such user" % names[0], 1)
    groups = [(0, "root")] if root else _GROUPS
    if "u" in o or "g" in o:
        yield (groups[0][1] if "n" in o else str(groups[0][0])) + "\n"
    elif "G" in o:
        yield " ".join([g[1] if "n" in o else str(g[0]) for g in groups]) + "\n"
    else:
        yield "uid=%d(%s) gid=%d(%s) groups=%s\n" % (groups[0][0], groups[0][1], groups[0][0], groups[0][1], ",".join(["%d(%s)" % g for g in groups]))
    return 0
def t_groups(sh, argv, io):
    yield ("root" if sh.root else " ".join([g[1] for g in _GROUPS])) + "\n"
    return 0
def t_env(sh, argv, io):
    args, more, drop = argv[1:], {}, False
    while args and (args[0].startswith("-") or "=" in args[0]):
        a = args.pop(0)
        if a in ("-i", "-", "--ignore-environment"):
            drop = True
        elif a == "-u" and args:
            more[args.pop(0)] = None
        elif "=" in a and not a.startswith("-"):
            more[a.split("=", 1)[0]] = a.split("=", 1)[1]
    if not args:
        out = [] if drop else [kv for kv in sh.environ() if kv.split("=", 1)[0] not in more]
        yield "".join([kv + "\n" for kv in out + [k + "=" + v for k, v in more.items() if v is not None]])
        return 0
    sub = sh.fork()
    if drop:
        sub.exported = set()
    for k, v in more.items():
        if v is None:
            sub.exported.discard(k)
        else:
            sub.set(k, v)
            sub.exported.add(k)
    status = yield from sub.call(args, io)
    return status
def t_printenv(sh, argv, io):
    names = [a for a in argv[1:] if not a.startswith("-")]
    env = dict([kv.split("=", 1) for kv in sh.environ()])
    if not names:
        yield "".join([kv + "\n" for kv in sh.environ()])
        return 0
    yield "".join([env[n] + "\n" for n in names if n in env])
    return 0 if all([n in env for n in names]) else 1
def t_clear(sh, argv, io):
    yield "\x1b[H\x1b[2J\x1b[3J"
    return 0
def t_tput(sh, argv, io):  # what a script asks its terminal: how big it is, and the codes that clear it or move the cursor
    args = argv[1:]
    if not args:
        raise Failed("tput: usage: tput [-V] [-S] [-T term] capname", 2)
    wide, high = _linux.window()
    codes = {"clear": "\x1b[H\x1b[2J", "home": "\x1b[H", "el": "\x1b[K", "ed": "\x1b[J", "sgr0": "\x1b[m", "bold": "\x1b[1m", "dim": "\x1b[2m", "smul": "\x1b[4m", "rmul": "\x1b[24m",
             "rev": "\x1b[7m", "smso": "\x1b[7m", "rmso": "\x1b[27m", "civis": "\x1b[?25l", "cnorm": "\x1b[?25h", "cuu1": "\x1b[A", "cud1": "\n", "cuf1": "\x1b[C", "cub1": "\b",
             "sc": "\x1b7", "rc": "\x1b8", "bel": "\x07", "smcup": "", "rmcup": "", "reset": "\x1b[H\x1b[2J", "init": ""}
    a = args[0]
    if a == "cols":
        yield "%d\n" % wide
    elif a == "lines":
        yield "%d\n" % high
    elif a == "colors":
        yield "8\n"
    elif a == "longname":
        yield "Linux console"
    elif a in ("cup", "setaf", "setab", "cuu", "cud", "cuf", "cub"):
        nums = [int(x) if x.isdigit() else 0 for x in args[1:]]
        if len(nums) < (2 if a == "cup" else 1):
            raise Failed("tput: %s: it needs %s" % (a, "a line and a column" if a == "cup" else "a number"), 2)
        yield ("\x1b[%d;%dH" % (nums[0] + 1, nums[1] + 1) if a == "cup" else "\x1b[%d%s" % (nums[0] if a not in ("setaf", "setab") else (30 if a == "setaf" else 40) + nums[0] % 8,
                                                                                       {"setaf": "m", "setab": "m", "cuu": "A", "cud": "B", "cuf": "C", "cub": "D"}[a]))
    elif a in codes:
        yield codes[a]
    else:
        raise Failed("tput: unknown terminfo capability '%s'" % a, 4)
    return 0
def t_stty(sh, argv, io):  # the terminal's settings: the lab's has its size, and nothing to set
    from _bashx import Terminal
    args = argv[1:]
    if not isinstance(io.inp, Terminal):
        raise Failed("stty: 'standard input': Inappropriate ioctl for device", 1)
    wide, high = _linux.window()
    if args == ["size"]:
        yield "%d %d\n" % (high, wide)
    elif not args:
        yield "speed 38400 baud; line = 0;\n-brkint -imaxbel iutf8\n"
    elif args in (["-a"], ["--all"]):
        yield ("speed 38400 baud; rows %d; columns %d; line = 0;\n" % (high, wide) +
               "intr = ^C; quit = ^\\; erase = ^?; kill = ^U; eof = ^D; eol = <undef>; eol2 = <undef>; swtch = <undef>; start = ^Q; stop = ^S; susp = ^Z; rprnt = ^R; werase = ^W; lnext = ^V;\n"
               "discard = ^O; min = 1; time = 0;\n-parenb -parodd -cmspar cs8 hupcl -cstopb cread -clocal -crtscts\n"
               "-ignbrk -brkint -ignpar -parmrk -inpck -istrip -inlcr -igncr icrnl ixon -ixoff -iuclc -ixany -imaxbel iutf8\n"
               "opost -olcuc -ocrnl onlcr -onocr -onlret -ofill -ofdel nl0 cr0 tab0 bs0 vt0 ff0\n"
               "isig icanon iexten echo echoe echok -echonl -noflsh -xcase -tostop -echoprt echoctl echoke -flusho -extproc\n")
    elif args == ["sane"]:
        pass
    else:
        raise Failed("stty: (the lab's terminal tells its size and its settings, stty size and stty -a, and has nothing that can be set)", 1)
    return 0
)py" R"py(def t_tty(sh, argv, io):
    from _bashx import Terminal
    yield "/dev/tty1\n" if isinstance(io.inp, Terminal) else "not a tty\n"
    return 0 if isinstance(io.inp, Terminal) else 1
def _cores():
    return max(1, len(re.findall(r"(?m)^processor\s*:", _told("/proc/cpuinfo"))))
def t_nproc(sh, argv, io):
    yield "%d\n" % _cores()
    return 0
def t_arch(sh, argv, io):
    yield "aarch64\n"
    return 0
def t_getconf(sh, argv, io):
    known = {"LONG_BIT": "64", "PAGE_SIZE": "4096", "PAGESIZE": "4096", "_NPROCESSORS_ONLN": str(_cores()), "_NPROCESSORS_CONF": str(_cores()), "ARG_MAX": "2097152", "CLK_TCK": "100"}
    if len(argv) < 2 or argv[1] not in known:
        raise Failed("getconf: Unrecognized variable `%s'" % (argv[1] if len(argv) > 1 else ""), 2)
    yield known[argv[1]] + "\n"
    return 0
def _size(kb, unit):  # for free
    if unit == "h":
        n = kb * 1024.0
        for u in ("B", "Ki", "Mi", "Gi", "Ti"):
            if n < 1024 or u == "Ti":
                break
            n /= 1024.0
        return ("%d%s" % (n, u)) if u == "B" or n >= 100 else ("%.0f%s" % (n, u)) if n >= 10 else ("%.1f%s" % (n, u))
    return str(kb // {"k": 1, "m": 1024, "g": 1048576, "b": 1}[unit] if unit != "b" else kb * 1024)
def t_free(sh, argv, io):
    o, names = options("free", argv[1:], "hmgkbtws", "", {"--human": "h", "--mega": "m", "--giga": "g", "--kilo": "k", "--bytes": "b", "--total": "t", "--wide": "w"})
    unit = "h" if "h" in o else "m" if "m" in o else "g" if "g" in o else "b" if "b" in o else "k"
    m = memory()
    total, free, avail = m.get("MemTotal", 0), m.get("MemFree", 0), m.get("MemAvailable", 0)
    cache = m.get("Buffers", 0) + m.get("Cached", 0) + m.get("SReclaimable", 0)
    shared, st, sf = m.get("Shmem", 0), m.get("SwapTotal", 0), m.get("SwapFree", 0)
    f = lambda k: _size(k, unit).rjust(12)
    out = "               total        used        free      shared  buff/cache   available\n"
    out += "Mem:    " + f(total) + f(total - avail) + f(free) + f(shared) + f(cache) + f(avail) + "\n"
    out += "Swap:   " + f(st) + f(st - sf) + f(sf) + "\n"
    if "t" in o:
        out += "Total:  " + f(total + st) + f(total - avail + st - sf) + f(free + sf) + "\n"
    yield out
    return 0
# ---- What runs
_SIZES = {"python3": (18004, 11520), "bash": (8604, 4224), "init": (168692, 11264), "systemd-journald": (41120, 13440), "systemd-udevd": (27484, 6912), "cron": (6612, 2688),
          "NetworkManager": (261000, 18432), "wpa_supplicant": (17680, 10752), "login": (10460, 4352), "kthreadd": (0, 0), "sh": (8604, 4224)}
def tasks(sh):  # all that run, as dicts; the command that asks is among them, as it is on a real system
    out, top = [], 0
    for pid, parent, root, real, argv, began, inp, busy, group, helper, halted, cpu, share, threads in _linux.seen():
        name = argv[0].rsplit("/", 1)[-1].lstrip("-[").rstrip("]") if argv else "?"
        size = _SIZES.get(name, (8604, 4224))
        name = "systemd" if pid == 1 else name  # (the first program is started as /sbin/init, and is systemd)
        out.append({"pid": pid, "ppid": parent, "user": "root" if root else "pi", "argv": list(argv), "began": began, "tty": "tty1" if inp == 0 else "?", "busy": busy and real and not helper, "real": real,
                    "group": group, "name": name, "vsz": size[0], "rss": size[1], "helper": helper, "halted": halted, "cpu": cpu, "share": share, "threads": threads})
        top = max(top, pid)
    # What was started from the terminal belongs to it, also when it reads nothing from it.
    on = set([t["pid"] for t in out if t["tty"] == "tty1" or t["argv"][:1] == ["/bin/login"]])
    for again in range(8):
        more = [t for t in out if t["pid"] not in on and t["ppid"] in on]
        if not more:
            break
        for t in more:
            on.add(t["pid"])
    for t in out:
        if t["pid"] in on:
            t["tty"] = "tty1"
    return out, top
def _line(t):
    return " ".join(t["argv"])
def _cpu(t, now):  # s of the processor's time that it has had: the system counts what each program computes, and not what it sleeps or waits
    return t.get("cpu", 0.0)
def _pcpu(t, now, whole=False):  # as ps counts it: the processor's time by the whole seconds that the program has been there (whole: the column C)
    secs = int(max(0.0, now - t["began"]))
    tenths = int(_cpu(t, now) * 1000.0 / secs) if secs > 0 else 0
    if whole:
        return min(99, tenths // 10)
    return "%d.%d" % (tenths // 10, tenths % 10) if tenths <= 999 else "%d" % (tenths // 10)
def _hms(s):
    return "%02d:%02d:%02d" % (s // 3600, s % 3600 // 60, s % 60)
def t_ps(sh, argv, io):
    args = argv[1:]
    rows, top = tasks(sh)
    now = _linux.now()
    me = {"pid": top + 1, "ppid": _linux.me()[0], "user": "root" if sh.root else "pi", "argv": list(argv), "began": now, "tty": "tty1", "busy": True, "real": False, "group": top + 1, "name": "ps",
          "vsz": 10236, "rss": 4480, "helper": False}
    rows.append(me)
    # Its options come in three ways, and it matters which: after a dash (-e, -f, -o pid,cmd), without one (a, u, x, as in "ps aux"), and as whole words (--pid).
    only, fields, every, text, plain, i = None, None, False, "", "", 0  # text: the letters after a dash; plain: those without one
    while i < len(args):
        a = args[i]
        i += 1
        if re.fullmatch(r"\d+(,\d+)*", a):
            only = (only or []) + [int(x) for x in a.split(",")]
            continue
        if a.startswith("--"):
            key, eq, v = a[2:].partition("=")
            if key in ("pid", "format", "user", "User", "ppid", "sort", "tty") and not eq and i < len(args):
                v = args[i]
                i += 1
            c = {"pid": "p", "format": "o", "user": "u", "User": "u", "ppid": "P"}.get(key, "")
        else:
            dash = a.startswith("-")
            letters, j, c, v = (a[1:] if dash else a), 0, "", ""
            while j < len(letters) and not c:
                if letters[j] in ("oOpqCtgGskuU" if dash else "oOpqtkU"):  # it takes what follows: the rest of the word, or the next word
                    c, v = letters[j], letters[j + 1:]
                    if v == "" and i < len(args):
                        v = args[i]
                        i += 1
                elif dash:
                    text += letters[j]
                else:
                    plain += letters[j]
                j += 1
        if c in ("o", "O"):
            fields = (fields or []) + v.replace(",", " ").split()
        elif c in ("p", "q"):
            only = (only or []) + [int(x) for x in re.findall(r"\d+", v)]
        elif c in ("u", "U"):
            rows, every = [r for r in rows if r["user"] in v.split(",") or str(0 if r["user"] == "root" else 1000) in v.split(",")], True
        elif c == "C":
            rows, every = [r for r in rows if r["name"] in v.split(",")], True
        elif c == "P":
            rows, every = [r for r in rows if str(r["ppid"]) in v.split(",")], True
    every = every or "e" in text or "A" in text or ("a" in plain and "x" in plain)
    if only is not None:
        rows = [r for r in rows if r["pid"] in only]
    elif not every:
        rows = [r for r in rows if r["tty"] == "tty1" and (r["user"] == me["user"] or "a" in plain + text)] if "x" not in plain + text else [r for r in rows if r["user"] == me["user"]]
    clock = lambda t: time.strftime("%H:%M", time.localtime(time.time() - (now - t["began"])))
    state = lambda t: ("T" if t.get("halted") else "R" if t["busy"] else "S") + ("s" if t["pid"] == t["group"] and t["name"] in ("bash", "init", "systemd", "login", "cron", "systemd-journald", "systemd-udevd", "NetworkManager", "wpa_supplicant") else "") + ("+" if t["tty"] == "tty1" and t["group"] == _linux.fore() else "")
    total = float(memory().get("MemTotal", 1) or 1)
    if fields:
        known = {"pid": ("PID", "%7s", lambda t: t["pid"]), "ppid": ("PPID", "%7s", lambda t: t["ppid"]), "user": ("USER", "%-8s", lambda t: t["user"]), "comm": ("COMMAND", "%-15s", lambda t: t["name"]),
                 "cmd": ("CMD", "%s", _line), "args": ("COMMAND", "%s", _line), "command": ("COMMAND", "%s", _line), "tty": ("TT", "%-8s", lambda t: t["tty"]), "stat": ("STAT", "%-4s", state),
                 "state": ("S", "%s", lambda t: state(t)[0]), "s": ("S", "%s", lambda t: state(t)[0]), "pcpu": ("%CPU", "%4s", lambda t: _pcpu(t, now)),
                 "%cpu": ("%CPU", "%4s", lambda t: _pcpu(t, now)), "pmem": ("%MEM", "%4s", lambda t: "%.1f" % (t["rss"] * 100.0 / total)),
                 "%mem": ("%MEM", "%4s", lambda t: "%.1f" % (t["rss"] * 100.0 / total)), "rss": ("RSS", "%5s", lambda t: t["rss"]), "vsz": ("VSZ", "%6s", lambda t: t["vsz"]),
                 "time": ("TIME", "%8s", lambda t: _hms(int(_cpu(t, now)))), "etime": ("ELAPSED", "%11s", lambda t: "%02d:%02d" % (int(max(0, now - t["began"])) // 60, int(max(0, now - t["began"])) % 60)),
                 "etimes": ("ELAPSED", "%7s", lambda t: int(max(0, now - t["began"]))), "pgid": ("PGID", "%7s", lambda t: t["group"]), "uid": ("UID", "%5s", lambda t: 0 if t["user"] == "root" else 1000),
                 "start": ("STARTED", "%8s", lambda t: time.strftime("%H:%M:%S", time.localtime(time.time() - (now - t["began"])))), "lstart": ("STARTED", "%24s", lambda t: time.strftime("%a %b %e %H:%M:%S %Y", time.localtime(time.time() - (now - t["began"])))),
                 "stime": ("STIME", "%5s", lambda t: time.strftime("%H:%M", time.localtime(time.time() - (now - t["began"])))),
                 "start_time": ("START", "%5s", lambda t: time.strftime("%H:%M", time.localtime(time.time() - (now - t["began"])))),
                 "ni": ("NI", "%3s", lambda t: 0), "pri": ("PRI", "%3s", lambda t: 19), "nlwp": ("NLWP", "%4s", lambda t: t.get("threads", 1)), "thcount": ("THCNT", "%5s", lambda t: t.get("threads", 1))}
        cols = []
        for f in fields:
            name, _, head = f.partition("=")
            if name.lower() not in known:
                raise Failed("error: unknown user-defined format specifier \"%s\"\n\nUsage:\n ps [options]\n\n Try 'ps --help <simple|list|output|threads|misc|all>'\n  or 'ps --help <s|l|o|t|m|a>'\n for additional help text.\n\nFor more details see ps(1)." % name, 1)
            k = known[name.lower()]
            cols.append((head if "=" in f else k[0], k[1], k[2]))
        out = []
        if any([c[0] for c in cols]):
            out.append(" ".join([(c[1] % c[0]) for c in cols]).rstrip())
        for t in rows:
            out.append(" ".join([(c[1] % c[2](t)) for c in cols]).rstrip())
        yield _cut(out, io, "w" in plain + text)
        return 0 if rows else 1
    if "u" in plain:  # ps aux, ps u
        out = ["USER         PID %CPU %MEM    VSZ   RSS TTY      STAT START   TIME COMMAND"]
        for t in rows:
            c = int(_cpu(t, now))
            out.append("%-8s %7d %4s %4.1f %6d %5d %-8s %-4s %5s %3d:%02d %s" % (t["user"], t["pid"], _pcpu(t, now), t["rss"] * 100.0 / total, t["vsz"], t["rss"], t["tty"], state(t), clock(t), c // 60, c % 60,
                                                                           _line(t)))
    elif "f" in text or "F" in text or "l" in text + plain:  # ps -ef, ps -f
        out = ["UID          PID    PPID  C STIME TTY          TIME CMD"]
        for t in rows:
            out.append("%-8s %7d %7d %2d %5s %-8s %8s %s" % (t["user"], t["pid"], t["ppid"], _pcpu(t, now, True), clock(t), t["tty"], _hms(int(_cpu(t, now))), _line(t)))
    else:
        out = ["    PID TTY          TIME CMD"]
        for t in rows:
            out.append("%7d %-8s %8s %s" % (t["pid"], t["tty"], _hms(int(_cpu(t, now))), t["name"]))
    yield _cut(out, io, "w" in plain + text)
    _linux.costs(0.012)
    return 0 if len(out) > 1 else 1
)py" R"py(def _cut(out, io, whole=False):  # lines for a terminal end at its edge (ps, top); whole: they are wanted whole (ps w)
    wide = _linux.window()[0] if io.out == 0 and not whole else 100000
    return "".join([x[:wide] + "\n" for x in out])
def _top(sh, most=None):
    rows, top = tasks(sh)
    now = _linux.now()
    rows.append({"pid": top + 1, "ppid": 0, "user": "root" if sh.root else "pi", "argv": ["top"], "began": now, "tty": "tty1", "busy": False, "real": False, "group": top + 1, "name": "top", "vsz": 11700, "rss": 5120,
                 "helper": False})
    m, l = memory(), loads()
    busy, held = len([t for t in rows if t["busy"] and not t.get("halted")]), len([t for t in rows if t.get("halted")])
    count = int(l[3].split("/")[-1]) if "/" in l[3] else len(rows)
    cores = float(_cores())
    us = min(100.0, sum([t.get("share", 0.0) for t in rows]) * 100.0 / cores)  # (of all cores together, as top has it in this line)
    mib = lambda k: m.get(k, 0) / 1024.0
    used = mib("MemTotal") - mib("MemFree") - mib("Buffers") - mib("Cached")
    out = ["top - %s up %s,  1 user,  load average: %s, %s, %s" % (time.strftime("%H:%M:%S"), _since(up()), l[0], l[1], l[2]),
           "Tasks: %3d total, %3d running, %3d sleeping, %3d stopped,   0 zombie" % (count, max(1, busy), count - max(1, busy) - held, held),
           "%%Cpu(s): %4.1f us, %4.1f sy,  0.0 ni, %4.1f id,  0.0 wa,  0.0 hi,  0.0 si,  0.0 st " % (us * 0.97 + 0.4, us * 0.03 + 0.3, max(0.0, 99.3 - us)),
           "MiB Mem : %8.1f total, %8.1f free, %8.1f used, %8.1f buff/cache     " % (mib("MemTotal"), mib("MemFree"), used, mib("Buffers") + mib("Cached")),
           "MiB Swap: %8.1f total, %8.1f free, %8.1f used. %8.1f avail Mem " % (mib("SwapTotal"), mib("SwapFree"), mib("SwapTotal") - mib("SwapFree"), mib("MemAvailable")), "",
           "    PID USER      PR  NI    VIRT    RES    SHR S  %CPU  %MEM     TIME+ COMMAND"]
    rows = sorted(rows, key=lambda t: (-int(t.get("share", 0.0) * 1000.0 + 0.5), not t["busy"], not t["real"], -t["pid"]))
    for t in rows[:most]:
        c = _cpu(t, now)
        out.append("%7d %-8s %3d %3d %7d %6d %6d %s %5.1f %5.1f %3d:%05.2f %s" % (t["pid"], t["user"], 20, 0, t["vsz"], t["rss"], t["rss"] * 5 // 9, "T" if t.get("halted") else "R" if t["busy"] or t["name"] == "top" else "S", t.get("share", 0.0) * 100.0,
                                                                            t["rss"] * 100.0 / (m.get("MemTotal", 1) or 1), int(c) // 60, c % 60, t["name"]))
    return "".join([x + "\n" for x in out])
def _keyed(wait):  # waits so long, or until a line is typed: True if it says q, False if it says something else, None if the time is over
    end = time.time() + wait
    while True:
        if _core.waiting() > 0:
            line = _core.typed(-1, False, False)
            if line is not None:
                return line.strip()[:1] in ("q", "Q")
        left = end - time.time()
        if left <= 0:
            return None
        time.sleep(min(0.1, left))
def t_top(sh, argv, io):
    o, names = options(argv[0], argv[1:], "bHic1", "ndpu", {})
    note = "(the lab's htop shows the table of its top)\n" if argv[0] == "htop" else ""
    rounds = whole("top", o["n"]) if "n" in o else None
    try:
        every = float(o.get("d", "3"))
    except ValueError:
        raise Failed("top: bad delay interval '%s'" % o["d"], 1)
    if "b" in o or io.out != 0:  # one after the other, for a file or a pipe
        k = 0
        while rounds is None or k < rounds:
            yield ("\n" if k else note) + _top(sh)
            k += 1
            if rounds is None or k < rounds:
                time.sleep(every)
        return 0
    k = 0
    while rounds is None or k < rounds:  # until q or Ctrl+C. (top takes single keys; the lab's terminal gives it whole lines: q and Enter.)
        high = _linux.window()[1]  # (it fills the terminal: seven lines above the programs, and one is left for the cursor)
        yield "\x1b[H\x1b[2J" + _cut((note + _top(sh, max(1, high - 8 - (1 if note else 0)))).rstrip("\n").split("\n"), io)
        k += 1
        if (rounds is None or k < rounds) and _keyed(every):
            break
    return 0
def _match(sh, argv, name):  # the options of pgrep and pkill: (those that fit, signal, the rest of the options)
    o, names = options(name, argv[1:], "flaxnovc", "uPt", {"--full": "f", "--list-name": "l", "--list-full": "a", "--exact": "x", "--newest": "n", "--oldest": "o", "--inverse": "v", "--count": "c", "--signal": "S"})
    if not names and "u" not in o:
        raise Failed("%s: no matching criteria specified\nTry `%s --help' for more information." % (name, name), 2)
    try:
        rx = re.compile(names[0]) if names else None
    except re.error:
        raise Failed("%s: regex error" % name, 2)
    rows, top = tasks(sh)
    mine = _linux.me()[0]
    out = []
    for t in rows:
        if t["pid"] == mine and t["name"] in ("pgrep", "pkill"):  # (neither ever finds itself. At the prompt it is a part of the shell, and the shell is found as every other program)
            continue
        text = _line(t) if "f" in o else t["name"][:15]
        good = rx is None or (rx.fullmatch(text) if "x" in o else rx.search(text)) is not None
        if "u" in o and t["user"] != o["u"] and str(0 if t["user"] == "root" else 1000) != o["u"]:
            good = False
        if "P" in o and str(t["ppid"]) != o["P"]:
            good = False
        if good != ("v" in o):
            out.append(t)
    if "n" in o:
        out = out[-1:]
    if "o" in o:
        out = out[:1]
    return out, o
def t_pgrep(sh, argv, io):
    rows, o = _match(sh, argv, "pgrep")
    if "c" in o:
        yield "%d\n" % len(rows)
    else:
        yield "".join([("%d %s\n" % (t["pid"], _line(t) if "a" in o else t["name"])) if "a" in o or "l" in o else "%d\n" % t["pid"] for t in rows])
    return 0 if rows else 1
def _end(sh, io, name, rows, sig):
    status = 1
    for t in rows:
        if not t["real"] or (t["user"] == "root" and not sh.root):
            io.err("%s: killing pid %d failed: Operation not permitted\n" % (name, t["pid"]))
        elif _linux.kill(t["pid"], sig):
            status = 0
    return status
def t_pkill(sh, argv, io):
    from _bashj import signal_number
    args, sig = list(argv), 15
    if len(args) > 1 and re.fullmatch(r"-([A-Z]+[A-Z0-9]*|\d+)", args[1]):
        sig = signal_number(args[1][1:])
        del args[1]
    elif len(args) > 2 and args[1] in ("--signal", "-s"):
        sig = signal_number(args[2])
        del args[1:3]
    if sig is None:
        raise Failed("pkill: invalid signal", 2)
    rows, o = _match(sh, args, "pkill")
    status = _end(sh, io, "pkill", rows, sig)
    if False:
        yield ""
    return status if rows else 1
def t_killall(sh, argv, io):
    from _bashj import signal_number
    args, sig = argv[1:], 15
    while args and args[0].startswith("-"):
        a = args.pop(0)
        if a in ("-s", "--signal") and args:
            sig = signal_number(args.pop(0))
        elif re.fullmatch(r"-([A-Z]+[A-Z0-9]*|\d+)", a):
            sig = signal_number(a[1:])
    if not args:
        raise Failed("Usage: killall [OPTION]... [--] NAME...", 1)
    rows, top = tasks(sh)
    status = 0
    for n in args:
        fit = [t for t in rows if t["name"] == n]
        if not fit:
            io.err("%s: no process found\n" % n)
            status = 1
        elif _end(sh, io, "killall", fit, sig):
            status = 1
    if False:
        yield ""
    return status
def t_pidof(sh, argv, io):
    names = [a for a in argv[1:] if not a.startswith("-")]
    rows, top = tasks(sh)
    fit = [str(t["pid"]) for t in rows if t["name"] in names or (t["argv"] and t["argv"][0] in names)]
    if fit:
        yield " ".join(fit[::-1]) + "\n"
    return 0 if fit else 1
def t_w(sh, argv, io):
    l = loads()
    out = "" if argv[0] == "who" else " %s up %s,  1 user,  load average: %s, %s, %s\nUSER     TTY      FROM             LOGIN@   IDLE   JCPU   PCPU  WHAT\n" % (time.strftime("%H:%M:%S"), _since(up()), l[0], l[1], l[2])
    since = time.localtime(time.time() - up() + 8)
    if argv[0] == "who" and "-b" in argv[1:]:
        yield "         system boot  %s\n" % time.strftime("%Y-%m-%d %H:%M", time.localtime(time.time() - up()))
        return 0
    if argv[0] == "who":
        out += "pi       tty1         %s\n" % time.strftime("%Y-%m-%d %H:%M", since)
    else:
        out += "pi       tty1     -                %s    0.00s  0.05s  0.00s w\n" % time.strftime("%H:%M", since)
    yield out
    return 0
def t_watch(sh, argv, io):
    args, every = argv[1:], 2.0
    while args and args[0].startswith("-"):
        a = args.pop(0)
        if a in ("-n", "--interval") and args:
            try:
                every = max(0.1, float(args.pop(0)))
            except ValueError:
                raise Failed("watch: failed to parse argument: '%s'" % a, 1)
        elif a.startswith("-n") and len(a) > 2:
            every = max(0.1, float(a[2:]))
    if not args:
        raise Failed("Usage:\n watch [options] command", 1)
    line = " ".join(args)
    while True:  # until Ctrl+C
        text = sh.capture(line, io)
        wide, high = _linux.window()
        # Its first line, as watch lays it out: the interval and the command on the left, the computer's name and the time on the right, and
        # whatever does not fit gives way in this order: the command, the interval.
        stamp, first, row = "%s: %s" % (host(), time.strftime("%a %b %e %H:%M:%S %Y")), "Every %.1fs: " % every, [" "] * wide
        def put(at, s):
            for i in range(len(s)):
                if 0 <= at + i < wide:
                    row[at + i] = s[i]
        room = len(stamp) + 1 + len(first)
        if room + 1 <= wide:
            put(0, first)
            if room + 4 > wide:
                put(wide - len(stamp) - 5, "... " if room + 2 <= wide else "")
            elif room + len(line) > wide:
                put(len(first), line[:wide - room - 4])
                put(wide - len(stamp) - 5, "... ")
            else:
                put(len(first), line)
        if len(stamp) + 1 <= wide:
            put(wide - len(stamp), stamp)
        yield "\x1b[H\x1b[2J" + "".join(row).rstrip() + "\n\n" + "".join([x[:wide] + "\n" for x in text.split("\n")[:max(1, high - 3)]])
        time.sleep(every)
)py" R"py(def t_timeout(sh, argv, io):
    from _bashj import signal_number
    args, sig = argv[1:], 15
    while args and args[0].startswith("-"):
        a = args.pop(0)
        if a in ("-s", "--signal") and args:
            sig = signal_number(args.pop(0))
        elif a.startswith("--signal="):
            sig = signal_number(a[9:])
    m = re.fullmatch(r"(\d+\.?\d*|\.\d+)([smhd]?)", args[0]) if args else None
    if not m or len(args) < 2:
        raise Failed("timeout: invalid time interval \u2018%s\u2019\nTry 'timeout --help' for more information." % args[0] if args else "timeout: missing operand\nTry 'timeout --help' for more information.", 125)
    limit = float(m.group(1)) * {"": 1, "s": 1, "m": 60, "h": 3600, "d": 86400}[m.group(2)]
    out = io.out if io.out is not None else _linux.pipe()
    errs = io.errfd if io.errfd is not None else out
    cmd = args[1:]
    code = None if cmd[0] in ("python3", "python", "/usr/bin/python3", "/usr/bin/python") else "import _bash\n_bash.main()\n"
    started = cmd if code is None else ["bash", "-c", " ".join([quote(w) for w in cmd])]
    pid = _linux.spawn(started, code, None, out, errs, sh.cwd, sh.environ(), 0, None, 0, sh.root)
    if not isinstance(pid, int):
        if io.out is None:
            _linux.shut(out)
        raise Failed(pid[1], 127 if pid[0] == 2 else 126)
    end, status, late = _linux.now() + limit, None, False
    try:
        while status is None:
            if io.out is None:
                data = _linux.read(out, False)
                if data:
                    yield data
            status = _linux.wait(pid, False)
            if status is None:
                if _linux.now() >= end and not late:
                    late = True
                    _linux.kill(-pid, sig or 15)
                    _linux.kill(pid, sig or 15)
                time.sleep(0.01)
        if io.out is None:
            data = _linux.read(out, False)
            if data:
                yield data
    finally:
        if status is None:
            _linux.kill(-pid, 9)
            _linux.wait(pid, False)
        if io.out is None:
            _linux.shut(out)
    return (137 if sig == 9 else 124) if late else status  # (what is ended with SIGKILL cannot say anything itself)
# ---- What a Raspberry Pi tells about itself
def t_lsb(sh, argv, io):
    rel = dict(re.findall(r'(?m)^(\w+)="?([^"\n]*)"?$', _told("/etc/os-release")))
    rows = [("Distributor ID", "i", rel.get("NAME", "Debian GNU/Linux").split()[0]), ("Description", "d", rel.get("PRETTY_NAME", "Debian GNU/Linux 13 (trixie)")), ("Release", "r", rel.get("VERSION_ID", "13")),
            ("Codename", "c", rel.get("VERSION_CODENAME", "trixie"))]
    text = "".join([a.lstrip("-") for a in argv[1:]])
    out = "No LSB modules are available.\n" if "a" in text else ""
    for name, k, v in rows:
        if "a" in text or k in text:
            out += v + "\n" if "s" in text else "%s:\t%s\n" % (name, v)
    yield out
    return 0
def t_lscpu(sh, argv, io):
    info = _told("/proc/cpuinfo")
    part = re.search(r"CPU part\s*:\s*(\S+)", info)
    name = {"0xd0b": "Cortex-A76", "0xd08": "Cortex-A72", "0xd03": "Cortex-A53"}.get(part.group(1) if part else "", "Cortex-A72")
    top = {"Cortex-A76": ("2400.0000", "1500.0000"), "Cortex-A72": ("1800.0000", "600.0000"), "Cortex-A53": ("1000.0000", "600.0000")}[name]
    n = _cores()
    yield ("Architecture:                aarch64\n  CPU op-mode(s):            32-bit, 64-bit\n  Byte Order:                Little Endian\nCPU(s):                      %d\n  On-line CPU(s) list:       0-%d\n"
           "Vendor ID:                   ARM\n  Model name:                %s\n    Model:                   %s\n    Thread(s) per core:      1\n    Core(s) per cluster:     %d\n    Socket(s):               -\n"
           "    Cluster(s):              1\n    CPU(s) scaling MHz:      100%%\n    CPU max MHz:             %s\n    CPU min MHz:             %s\n") % (n, n - 1, name, "1" if name == "Cortex-A76" else "3" if name == "Cortex-A72" else "4", n, top[0], top[1])
    return 0
def t_lsblk(sh, argv, io):
    yield ("NAME        MAJ:MIN RM  SIZE RO TYPE MOUNTPOINTS\nmmcblk0     179:0    0 29.7G  0 disk \n\u251c\u2500mmcblk0p1 179:1    0  512M  0 part /boot/firmware\n\u2514\u2500mmcblk0p2 179:2    0 29.2G  0 part /\n")
    return 0
def t_lsusb(sh, argv, io):
    five = "Cortex-A76" in _told("/proc/cpuinfo") or "0xd0b" in _told("/proc/cpuinfo")
    zero = "0xd03" in _told("/proc/cpuinfo")
    yield ("Bus 001 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub\n" if zero else
           "Bus 001 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub\nBus 002 Device 001: ID 1d6b:0003 Linux Foundation 3.0 root hub\n" + ("Bus 003 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub\nBus 004 Device 001: ID 1d6b:0003 Linux Foundation 3.0 root hub\n" if five else
           "Bus 001 Device 002: ID 2109:3431 VIA Labs, Inc. Hub\n"))
    return 0
def t_mount(sh, argv, io):
    if len(argv) > 1:
        raise Failed("mount: (the lab's Raspberry Pi has its card and nothing else to mount: a microSD module is reached through its library)", 1)
    yield "".join(["%s on %s type %s (%s)\n" % tuple(l.split()[:4]) for l in _told("/proc/mounts").splitlines() if len(l.split()) >= 4])
    return 0
def t_dmesg(sh, argv, io):  # (on Raspberry Pi OS everybody may read it, unlike on plain Debian)
    model = _told("/proc/device-tree/model").rstrip("\0\n") or "Raspberry Pi"
    chip = {"PI5": "0x414fd0b1", "PIZERO": "0x410fd034"}.get(_core.board(), "0x410fd083")
    radio = "brcm/brcmfmac43436-sdio for chip BCM43430/2" if _core.board() == "PIZERO" else "brcm/brcmfmac43455-sdio for chip BCM4345/6"
    rows = [(0.0, "Booting Linux on physical CPU 0x0000000000 [%s]" % chip), (0.0, "Linux version %s (serge@raspberrypi.com) (aarch64-linux-gnu-gcc-14 (Debian 14.2.0-19) 14.2.0, GNU ld (GNU Binutils for Debian) 2.44) #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16)" % kernel()),
            (0.0, "Machine model: " + model), (0.000312, "Memory: %dK/%dK available" % (memory().get("MemTotal", 0), memory().get("MemTotal", 0) + 61440)), (0.08211, "smp: Brought up 1 node, %d CPUs" % _cores()),
            (1.312, "mmc0: new ultra high speed DDR50 SDHC card at address aaaa"), (1.3201, "mmcblk0: mmc0:aaaa SC32G 29.7 GiB"), (2.41, "EXT4-fs (mmcblk0p2): mounted filesystem r/w with ordered data mode. Quota mode: none."),
            (4.905, "i2c_dev: i2c /dev entries driver"), (6.77, "brcmfmac: brcmf_fw_alloc_request: using " + radio), (9.118, "Bluetooth: hci0: BCM: chip id 107"),
            (11.42, "systemd[1]: Reached target multi-user.target - Multi-User System.")]
    yield "".join(["[%12.6f] %s\n" % r for r in rows])
    return 0
def t_lsmod(sh, argv, io):  # (a few of the many: the radio, the buses of the header, and what reads the board's own sensors)
    rows = [("brcmfmac_wcc", 12288, "0"), ("brcmfmac", 352256, "1 brcmfmac_wcc"), ("cfg80211", 995328, "1 brcmfmac")]
    if _core.board() == "PI5":  # its header hangs on a chip of its own, the RP1, with other parts for the buses
        rows += [("i2c_designware_platform", 20480, "0"), ("i2c_designware_core", 32768, "1 i2c_designware_platform"), ("spi_dw_mmio", 16384, "0"), ("spi_dw", 28672, "1 spi_dw_mmio"),
                 ("rp1_adc", 12288, "0"), ("pwm_fan", 20480, "0"), ("raspberrypi_gpiomem", 12288, "0")]
    else:
        rows += [("bcm2835_v4l2", 40563, "0"), ("i2c_bcm2835", 16384, "0"), ("spi_bcm2835", 20480, "0")]
    rows += [("i2c_dev", 16384, "0"), ("spidev", 20480, "0"), ("raspberrypi_hwmon", 12288, "0"), ("uio_pdrv_genirq", 16384, "0")]
    yield "Module                  Size  Used by\n" + "".join(["%-19s %8d  %s\n" % r for r in rows])
    return 0
def t_quiet(sh, argv, io):  # they do what they are for, and say nothing: sync, modprobe, ldconfig, udevadm
    if argv[0] == "swapon" and (len(argv) == 1 or argv[1] in ("--show", "-s", "--summary")):  # (what there is to swap to: everybody may ask)
        yield _told("/proc/swaps") if argv[1:2] in (["-s"], ["--summary"]) else "NAME      TYPE SIZE USED PRIO\n/var/swap file 512M   0B   -2\n"
        return 0
    if argv[0] in ("modprobe", "rmmod", "insmod", "ldconfig", "udevadm", "depmod", "partprobe", "swapoff", "swapon") and not sh.root and not (argv[0] == "udevadm" and "info" in argv):
        raise Failed("%s: ERROR: could not insert '%s': Operation not permitted" % (argv[0], argv[-1]) if argv[0] == "modprobe" and len(argv) > 1 else "%s: Operation not permitted" % argv[0], 1)
    if False:
        yield ""
    return 0
def t_timedatectl(sh, argv, io):
    if len(argv) > 1 and argv[1] not in ("status", "show"):
        raise Failed("Failed to %s: (the clock of the lab's Raspberry Pi is the lab's: it cannot be set)" % argv[1].replace("-", " "), 1)
    zone = _told("/etc/timezone").strip() or "Etc/UTC"
    yield ("               Local time: %s\n           Universal time: %s\n                 RTC time: n/a\n                Time zone: %s (%s, +0000)\nSystem clock synchronized: yes\n              NTP service: active\n"
           "          RTC in local TZ: no\n") % (time.strftime("%a %Y-%m-%d %H:%M:%S %Z"), time.strftime("%a %Y-%m-%d %H:%M:%S UTC", time.gmtime()), zone, time.strftime("%Z"))
    return 0
)py" R"py(def t_cal(sh, argv, io):
    import datetime
    now = time.localtime()
    try:
        month, year = (int(argv[1]), int(argv[2])) if len(argv) > 2 else (now[1], int(argv[1]) if len(argv) > 1 else now[0])
        first = datetime.date(year, month, 1)
    except ValueError:
        raise Failed("cal: not a valid month or year", 1)
    days = ((datetime.date(year + (month == 12), month % 12 + 1, 1)) - first).days
    title = first.strftime("%B %Y")
    out = [title.center(20).rstrip(), "Su Mo Tu We Th Fr Sa"]
    row = "   " * ((first.weekday() + 1) % 7)
    for d in range(1, days + 1):
        row += "%2d " % d
        if len(row) >= 21:
            out.append(row.rstrip())
            row = ""
    if row.strip():
        out.append(row.rstrip())
    yield "".join([x + "\n" for x in out])
    return 0
# ---- What the lab's Raspberry Pi cannot do, said honestly
_NOTES = {
    "apt": "(the lab's Raspberry Pi has no archive of packages to install from. The libraries that the lab's Python knows are there already:  pip list  names them)",
    "pip": "(the lab's Raspberry Pi cannot fetch libraries from the internet. Those that the lab's Python knows are there already:  pip list  names them)",
    "editor": "(the lab's terminal shows lines, not a whole screen, so %s cannot run in it. Edit the file in the lab's own editor, or write it here:  cat > %s <<'END'  and then its lines, and END on a line of its own)",
    "git": "(the lab's Raspberry Pi is not connected to the internet outside the lab, so %s has nothing to fetch from)",
    "copy": "(the lab's network ends at its router, and no computer in it takes files this way: there is nothing for %s to copy from or to)",
    "ssh": "(the lab's Raspberry Pi has one terminal, this one: there is no other computer to log in from or to)",
    "man": "(the lab's Raspberry Pi has no manual pages.  help  lists the commands that it knows)",
    "passwd": "(the lab's Raspberry Pi asks for no password: sudo works at once, as on a fresh Raspberry Pi OS)",
    "desktop": "(the lab's Raspberry Pi has no desktop: it is a Raspberry Pi OS Lite with this terminal)",
}
_OWN = set(("abc argparse array ast asyncio base64 binascii bisect builtins calendar codecs collections colorsys configparser contextlib copy csv ctypes dataclasses datetime decimal difflib enum "
            "errno fnmatch fractions functools gc getopt getpass glob gzip hashlib heapq hmac html http importlib inspect io ipaddress itertools json keyword logging math mimetypes numbers operator os "
            "pathlib pickle platform pprint queue random re sched secrets select selectors shlex shutil signal socket socketserver sqlite3 ssl stat statistics string struct subprocess sys tempfile "
            "textwrap threading time timeit traceback types typing unittest urllib uuid warnings weakref zlib zoneinfo").split())  # Python's own libraries
def _libraries():  # pip list: what the lab's Python has besides Python's own. (No versions: they would be invented.)
    names = set(["gpiozero", "RPi", "numpy"])
    for n in _linux.books():
        if n.split(".")[0] not in _OWN:
            names.add(n.split(".")[0])
    out, line = "(the lab's Python has these libraries besides Python's own, by the names that a program imports. It cannot fetch others:)\n", ""
    for n in sorted(names, key=lambda n: n.lower()):
        if len(line) + len(n) + 2 > 78:
            out, line = out + line.rstrip() + "\n", ""
        line += n + "  "
    return out + line.rstrip() + "\n"
def t_note(sh, argv, io):
    name = argv[0]
    rest = [a for a in argv[1:] if not a.startswith("-")]
    if name in ("apt", "apt-get", "apt-cache", "dpkg", "aptitude", "snap", "rpi-update", "rpi-eeprom-update"):
        if name in ("apt", "apt-get") and rest and rest[0] in ("install", "update", "upgrade", "full-upgrade", "remove", "purge", "autoremove", "dist-upgrade") and not sh.root:
            e = "Error: " if name == "apt" else "E: "  # (apt 3 writes the word out; apt-get keeps the letter)
            if rest[0] == "update":
                raise Failed(e + "Could not open lock file /var/lib/apt/lists/lock - open (13: Permission denied)\n" + e + "Unable to lock directory /var/lib/apt/lists/", 100)
            raise Failed(e + "Could not open lock file /var/lib/dpkg/lock-frontend - open (13: Permission denied)\n" + e +
                         "Unable to acquire the dpkg frontend lock (/var/lib/dpkg/lock-frontend), are you root?", 100)
        raise Failed("%s: %s" % (name, _NOTES["apt"]), 100)
    if name in ("pip", "pip3", "pipx"):
        if argv[1:2] in (["--version"], ["-V"]):
            yield "pip 25.1.1 from /usr/lib/python3/dist-packages/pip (python 3.13)\n" if name != "pipx" else "1.7.1\n"
            return 0
        if rest[:1] in (["list"], ["freeze"]):
            yield _libraries()
            return 0
        if rest[:1] == ["install"]:
            have = []
            for lib in rest[1:]:
                try:
                    __import__(lib.split("=")[0].split("[")[0].replace("-", "_").lower() if lib.lower() not in ("rpi.gpio", "pyserial", "pillow", "opencv-python") else {"rpi.gpio": "RPi.GPIO", "pyserial": "serial",
                               "pillow": "PIL", "opencv-python": "cv2"}[lib.lower()])
                    have.append(lib)
                except Exception:
                    pass
            if have and len(have) == len(rest) - 1:
                yield "".join(["Requirement already satisfied: %s in /usr/lib/python3/dist-packages\n" % lib for lib in have])
                return 0
        raise Failed("%s: %s" % (name, _NOTES["pip"]), 1)
    if name in ("nano", "vi", "vim", "emacs", "pico", "ed", "mcedit", "joe"):
        raise Failed("%s: %s" % (name, _NOTES["editor"] % (name, rest[0] if rest else "FILE")), 1)
    if name in ("git", "svn", "rsync", "scp", "sftp", "ftp"):
        raise Failed("%s: %s" % (name, _NOTES["git" if name in ("git", "svn") else "copy"] % name), 1)
    if name in ("ssh", "telnet", "screen", "tmux", "ssh-keygen"):
        raise Failed("%s: %s" % (name, _NOTES["ssh"]), 1)
    if name in ("man", "info", "apropos", "whatis"):
        raise Failed("%s: %s" % (name, _NOTES["man"]), 1)
    if name in ("passwd", "su", "adduser", "useradd", "usermod", "visudo", "chsh"):
        raise Failed("%s: %s" % (name, _NOTES["passwd"]), 1)
    raise Failed("%s: %s" % (name, _NOTES["desktop"]), 1)
TABLE = {"uptime": _tool(t_uptime), "uname": _tool(t_uname), "hostname": _tool(t_hostname), "whoami": _tool(t_whoami), "id": _tool(t_id), "groups": _tool(t_groups), "env": _tool(t_env),
         "printenv": _tool(t_printenv), "clear": _tool(t_clear), "reset": _tool(t_clear), "tty": _tool(t_tty), "nproc": _tool(t_nproc), "arch": _tool(t_arch), "getconf": _tool(t_getconf), "free": _tool(t_free),
         "ps": _tool(t_ps), "top": _tool(t_top), "htop": _tool(t_top), "tput": _tool(t_tput), "stty": _tool(t_stty), "pgrep": _tool(t_pgrep), "pkill": _tool(t_pkill), "killall": _tool(t_killall), "pidof": _tool(t_pidof), "w": _tool(t_w), "who": _tool(t_w),
         "watch": _tool(t_watch), "timeout": _tool(t_timeout), "lsb_release": _tool(t_lsb), "lscpu": _tool(t_lscpu), "lsblk": _tool(t_lsblk), "lsusb": _tool(t_lsusb), "mount": _tool(t_mount),
         "dmesg": _tool(t_dmesg), "lsmod": _tool(t_lsmod), "timedatectl": _tool(t_timedatectl), "cal": _tool(t_cal), "ncal": _tool(t_cal)}
for _n in ("sync", "modprobe", "rmmod", "insmod", "ldconfig", "udevadm", "depmod", "partprobe", "swapoff", "swapon"):
    TABLE[_n] = _tool(t_quiet)
for _n in ("apt", "apt-get", "apt-cache", "dpkg", "aptitude", "snap", "rpi-update", "rpi-eeprom-update", "pip", "pip3", "pipx", "nano", "vi", "vim", "emacs", "pico", "ed", "mcedit", "joe", "git", "svn", "rsync",
           "scp", "sftp", "ftp", "ssh", "telnet", "screen", "tmux", "ssh-keygen", "man", "info", "apropos", "whatis", "passwd", "su", "adduser", "useradd", "usermod", "visudo", "chsh", "startx", "xrandr",
           "chromium", "chromium-browser", "firefox", "thonny", "geany", "lxterminal", "xdg-open", "pcmanfm"):
    TABLE[_n] = _tool(t_note)
)py", nullptr},
    {"_tools", kPi, R"py(
import os, re, time, _core, _linux
import _bashx, _init
from _bashx import Failed, options, whole, why, quote, IO, Text
from _init import full, load, first, state, enabled, BUILT, WANTS, JOURNAL, CRON
# Commands for the services of the system, its journal, cron, and for switching it off.
def _tool(fn):
    def run(sh, argv, io):
        try:
            status = yield from fn(sh, argv, io)
        except Failed as e:
            io.err(e.text + "\n")
            status = e.status
        return status or 0
    return run
def _host():
    try:
        return open("/etc/hostname").read().strip() or "raspberrypi"
    except OSError:
        return "raspberrypi"
def ask(verb, name="", wait=30.0):  # asks the system's first program for something: (0 or what went wrong, what it says)
    me = _linux.me()[0]
    text = "ask %d %s %s" % (me, verb, name)
    if not _linux.post(1, text):
        pid = _linux.spawn(["/sbin/init", "late"], "import _init\n_init.main()\n", -1, -1, 0, "/", ["LANG=en_GB.UTF-8"], 0, 0, 1, True)
        if not isinstance(pid, int) or not _linux.post(1, text):
            return 1, "Failed to connect to bus: No such file or directory"
    end = _linux.now() + wait
    while True:
        msg = _linux.mail(max(0.0, end - _linux.now()))
        if msg is None:
            return 1, "Failed to %s %s: Connection timed out" % (verb, name)
        if msg.startswith("init "):
            status, said = (msg[5:].split("\t", 1) + [""])[:2]
            return int(status), said
LEVELS = ("emerg", "alert", "crit", "err", "warning", "notice", "info", "debug")
def _level(word, loose=False):  # syslog's number for how grave a line is, from its name or number (loose: the names that logger knows too); None: there is no such
    if word in LEVELS:
        return LEVELS.index(word)
    if loose and word in ("error", "warn", "panic"):
        return 3 if word == "error" else 4 if word == "warn" else 0
    if len(word) == 1 and word in "01234567":
        return int(word)
    return None
def journal():  # its lines: (when, unit, who said it, its number, what, how grave)
    try:
        f = open(JOURNAL)
        try:
            text = f.read()
        finally:
            f.close()
    except OSError:
        return []
    rows = []
    for line in text.splitlines():
        p = line.split("\t", 4)
        if len(p) == 5:
            said, level = p[4], 6
            if len(said) > 2 and said[0] == "<" and said[2] == ">" and said[1] in "01234567":  # (a line may begin with how grave it is, as for systemd's journal)
                said, level = said[3:], int(said[1])
            try:
                rows.append((float(p[0]), p[1], p[2], int(p[3]), said, level))
            except ValueError:
                pass
    if rows and rows[0][1] != "-- boot --":  # (its first lines belong to a start of the system too)
        rows.insert(0, (min(rows[0][0], time.time() - _init.up()), "-- boot --", "", 0, "boot", 6))
    return rows
def shown(row, how, host):
    t, unit, who, pid, text = row[:5]
    if how == "cat":
        return text
    if how in ("short-iso", "short-iso-precise"):
        stamp = time.strftime("%Y-%m-%dT%H:%M:%S", time.localtime(t)) + ("%+03d:00" % 0).replace("+00:00", "+00:00")
    elif how == "short-unix":
        stamp = "%.6f" % t
    elif how == "short-precise":
        stamp = time.strftime("%b %d %H:%M:%S", time.localtime(t)) + ".%06d" % int((t % 1) * 1e6)
    else:
        stamp = time.strftime("%b %d %H:%M:%S", time.localtime(t))
    return "%s %s %s[%d]: %s" % (stamp, host, who, pid, text)
def ago(s):
    s = int(max(0, s))
    if s < 60:
        return "%ds ago" % s
    if s < 3600:
        return "%dmin %ds ago" % (s // 60, s % 60) if s % 60 else "%dmin ago" % (s // 60)
    if s < 86400:
        return "%dh %dmin ago" % (s // 3600, s % 3600 // 60)
    return "%d day%s %dh ago" % (s // 86400, "" if s // 86400 == 1 else "s", s % 86400 // 3600)
def _cpu_ms(pid):  # ms of the processor's time that a service's program has had, with the programs that it has started
    own = _linux.spent(pid)
    if own is None:
        return 0
    total = own[0] + own[1]
    for row in _linux.seen():
        more = _linux.spent(row[0]) if row[1] == pid and row[3] else None
        total += more[0] + more[1] if more else 0.0
    return int(total * 1000.0)
def _threads(pid):  # the threads of a service's program and of the programs that it has started
    return max(1, sum([row[13] for row in _linux.seen() if row[0] == pid or (row[1] == pid and row[3])]))
def _stale(name, u):  # its file was changed after the system has read it
    read = _linux.note("unit-read:" + name)
    try:
        return bool(read) and not u["built"] and os.stat(u["path"]).st_mtime > float(read) + 0.0005
    except (OSError, ValueError):
        return False
def _main(u):  # the program that it runs, as its words
    line = (u["keys"].get("Service.ExecStart") or [""])[-1]
    return _init.words(line.lstrip("-@+!:"))
def status_of(name, io, lines=10):
    u = load(name)
    if u is None:
        io.err("Unit %s could not be found.\n" % name)
        return 4, ""
    active, sub, pid, since, code, result, restarts = state(name)
    mark = {"active": "\u25cf", "failed": "\u00d7", "activating": "\u25cf", "deactivating": "\u25cf"}.get(active, "\u25cb")
    desc = first(u, "Unit.Description")
    able = enabled(name, u)
    out = "%s %s%s\n" % (mark, name, " - " + desc if desc else "")
    out += "     Loaded: loaded (%s; %s%s)\n" % (u["path"], able, "; preset: enabled" if able != "static" else "")
    stamp = lambda t: time.strftime("%a %Y-%m-%d %H:%M:%S %Z", time.localtime(t))
    words = _main(u) if not u["built"] else [name.split(".")[0].split("@")[0]]
    prog = (words[0].rsplit("/", 1)[-1] if words else "?")
    if active == "active":
        out += "     Active: active (%s) since %s; %s\n" % (sub, stamp(since), ago(time.time() - since))
        if sub == "running":
            out += " Invocation: %s\n   Main PID: %d (%s)\n      Tasks: %d (limit: %d)\n        CPU: %s\n     CGroup: /system.slice/%s\n             \u2514\u2500%d %s\n" % (
                _init.ident(since), pid, prog, 1 if u["built"] else _threads(pid), 3918 if _core.board() != "PIZERO" else 382, _init.span(min(9999, int((time.time() - since) * 12) + 40) if u["built"] else _cpu_ms(pid)), name, pid,
                " ".join(words) if words else prog)
        else:
            out += "    Process: %d ExecStart=%s (code=exited, status=0/SUCCESS)\n   Main PID: %d (code=exited, status=0/SUCCESS)\n        CPU: %s\n" % (pid, " ".join(words), pid, _init.span(41 if _init.cpu_of(name) is None else _init.cpu_of(name)))
    elif active == "failed":
        c = int(code or 1)
        out += "     Active: failed (Result: %s) since %s; %s\n" % (result or "exit-code", stamp(since), ago(time.time() - since))
        if result != "start-limit-hit":
            out += "    Process: %d ExecStart=%s (%s)\n   Main PID: %d (%s)\n        CPU: %s\n" % (pid, " ".join(words), _init.result(c), pid, _init.result(c), _init.span(38 if _init.cpu_of(name) is None else _init.cpu_of(name)))
    elif active == "activating":
        out += "     Active: activating (%s) %ssince %s; %s\n" % (sub, "(Result: %s) " % result if result else "", stamp(since), ago(time.time() - since))
        if sub == "auto-restart":
            c = int(code or 1)
            out += "    Process: %d ExecStart=%s (%s)\n   Main PID: %d (%s)\n" % (pid, " ".join(words), _init.result(c), pid, _init.result(c))
    elif active == "deactivating":
        out += "     Active: deactivating (%s) since %s; %s\n   Main PID: %d (%s)\n" % (sub, stamp(since), ago(time.time() - since), pid, prog)
    else:
        out += "     Active: inactive (dead)%s\n" % (" since %s; %s" % (stamp(since), ago(time.time() - since)) if since else "")
        if pid and str(code) != "" and not u["built"] and _init.cpu_of(name) is not None:  # (it has run: what its program ended with is still known)
            c = int(code)
            out += "    Process: %d ExecStart=%s (%s)\n   Main PID: %d (%s)\n        CPU: %s\n" % (pid, " ".join(words), _init.result(c), pid, _init.result(c), _init.span(_init.cpu_of(name)))
    rows = [r for r in journal() if r[1] == name][-lines:] if lines else []
    if rows:
        host = _host()
        out += "\n" + "".join([shown(r, "short", host) + "\n" for r in rows])
    if _stale(name, u):
        io.err("Warning: The unit file, source configuration file or drop-ins of %s changed on disk. Run 'systemctl daemon-reload' to reload units.\n" % name)
    return (0 if active == "active" else 3), out
def _units(pattern=None):  # the names of all units that there are
    names = set(BUILT)
    for p in _init.PLACES:
        try:
            names |= set([n for n in os.listdir(p) if n.endswith(".service")])
        except OSError:
            pass
    names = sorted(names, key=lambda n: n.lower())
    if pattern is None:
        return names
    rx = re.compile(re.escape(pattern).replace("\\*", ".*").replace("\\?", "."))
    return [n for n in names if rx.fullmatch(n) or rx.fullmatch(n.rsplit(".", 1)[0])]
)py" R"py(def _denied(verb, name):
    return Failed("Failed to %s %s: Interactive authentication required.\nSee system logs and 'systemctl status %s' for details." % (verb, name, name), 1)
def t_systemctl(sh, argv, io):
    args, flags, props = [], set(), []
    rest = argv[1:]
    while rest:
        a = rest.pop(0)
        if a in ("-p", "--property", "-n", "--lines", "-t", "--type", "--state", "-o", "--output") and rest:
            v = rest.pop(0)
            props += v.split(",") if a in ("-p", "--property") else []
            flags.add(a + "=" + v)
        elif a.startswith("--property="):
            props += a[11:].split(",")
        elif a.startswith("-"):
            flags.add(a)
        else:
            args.append(a)
    if "--user" in flags:
        raise Failed("Failed to connect to user scope bus via local transport: (the lab's Raspberry Pi has the services of the system only: leave --user out, and write the unit into /etc/systemd/system)", 1)
    verb = args[0] if args else "list-units"
    names = [full(n) for n in args[1:]]
    now = "--now" in flags
    quiet = "-q" in flags or "--quiet" in flags
    if verb in ("reboot", "poweroff", "halt"):
        status = yield from t_shutdown(sh, [verb], io)
        return status
    if verb in ("start", "stop", "restart", "try-restart", "reload", "reload-or-restart", "kill"):
        if not names:
            raise Failed("Too few arguments.", 1)
        status = 0
        for n in names:
            if not sh.root:
                raise _denied(verb.split("-")[0], n)
            if load(n) is None:
                io.err("Failed to %s %s: Unit %s not found.\n" % (verb, n, n))
                status = 5
                continue
            if _stale(n, load(n)):
                io.err("Warning: The unit file, source configuration file or drop-ins of %s changed on disk. Run 'systemctl daemon-reload' to reload units.\n" % n)
            if verb in ("reload",):
                continue
            if verb == "try-restart" and state(n)[0] != "active":
                continue
            s, said = ask({"try-restart": "restart", "reload-or-restart": "restart", "kill": "stop"}.get(verb, verb), n)
            if said:
                io.err(said + "\n")
            status = s or status
        return status
    if verb == "daemon-reload":
        if not sh.root:
            raise Failed("Failed to reload daemon: Interactive authentication required.", 1)
        if _linux.notes("unit-read:"):
            ask("reload")
        return 0
    if verb in ("enable", "disable", "reenable"):
        if not names:
            raise Failed("Too few arguments.", 1)
        status = 0
        for n in names:
            if not sh.root:
                raise Failed("Failed to %s unit: Interactive authentication required." % verb, 1)
            u = load(n)
            if u is None:
                io.err("Failed to %s unit: Unit file %s does not exist.\n" % (verb, n) if verb != "disable" else "Failed to disable unit: Unit file %s does not exist.\n" % n)
                status = 1
                continue
            link = WANTS + "/" + n
            if u["built"]:
                _linux.note("off:" + n, "" if verb != "disable" else "1")
                if not quiet:
                    io.err(("Created symlink '%s' \u2192 '%s'.\n" % (link, u["path"])) if verb != "disable" else "Removed '%s'.\n" % link)
            elif verb == "disable":
                if os.path.exists(link):
                    os.remove(link)
                    if not quiet:
                        io.err("Removed '%s'.\n" % link)
            elif not (u["keys"].get("Install.WantedBy") or u["keys"].get("Install.RequiredBy")):
                io.err("The unit files have no installation config (WantedBy=, RequiredBy=, UpheldBy=,\nAlso=, or Alias= settings in the [Install] section, and DefaultInstance= for\ntemplate units). This means they are not meant to be enabled or disabled using systemctl.\n \n"
                       "Possible reasons for having these kinds of units are:\n\u2022 A unit may be statically enabled by being symlinked from another unit's\n  .wants/, .requires/, or .upholds/ directory.\n"
                       "\u2022 A unit's purpose may be to act as a helper for some other unit which has\n  a requirement dependency on it.\n\u2022 A unit may be started when needed via activation (socket, path, timer,\n  D-Bus, udev, scripted systemctl call, ...).\n"
                       "\u2022 In case of template units, the unit is meant to be enabled with some\n  instance name specified.\n")
            elif not os.path.exists(link):
                os.makedirs(WANTS, exist_ok=True)
                f = open(link, "w")  # (a real system makes a link here; the lab's files have none, so it is a file that names the unit)
                f.write(u["path"] + "\n")
                f.close()
                if not quiet:
                    io.err("Created symlink '%s' \u2192 '%s'.\n" % (link, u["path"]))
            if now:
                s, said = ask("stop" if verb == "disable" else "start", n)
                if said:
                    io.err(said + "\n")
                status = s or status
        return status
    if verb in ("is-active", "is-failed", "is-enabled"):
        if not names:
            raise Failed("Too few arguments.", 1)
        status, out = (1 if verb == "is-failed" else 3 if verb == "is-active" else 1), ""
        for n in names:
            u = load(n)
            if verb == "is-enabled":
                if u is None:
                    io.err("Failed to get unit file state for %s: No such file or directory\n" % n)
                    continue
                e = enabled(n, u)
                out += e + "\n"
                status = 0 if e in ("enabled", "static") else status
            else:
                a = state(n)[0] if u is not None else "inactive"
                out += a + "\n"
                status = 0 if a == ("failed" if verb == "is-failed" else "active") else status
        if not quiet:
            yield out
        return status
    if verb == "status":
        if not names:
            rows = [n for n in _units() if state(n)[0] == "active"]
            bad = [n for n in _units() if state(n)[0] == "failed"]
            yield "\u25cf %s\n    State: %s\n    Units: %d loaded (incl. loaded aliases)\n     Jobs: 0 queued\n   Failed: %d units\n    Since: %s; %s\n  systemd: 257.8-1~deb13u2\n   CGroup: /\n           \u2514\u2500system.slice\n%s" % (
                _host(), "degraded" if bad else "running", len(_units()) + 214, len(bad), time.strftime("%a %Y-%m-%d %H:%M:%S %Z", time.localtime(time.time() - _init.up() + 9)), ago(_init.up() - 9),
                "".join(["             \u251c\u2500%s\n" % n for n in rows]))
            return 0
        lines, status = 10, 0
        for f in flags:
            if f.startswith("-n=") or f.startswith("--lines="):
                lines = whole("systemctl", f.split("=", 1)[1])
        for k, n in enumerate(names):
            s, out = status_of(n, io, lines)
            yield ("\n" if k and out else "") + out
            status = s or status
        return status
    if verb == "cat":
        status = 0
        for n in names:
            u = load(n)
            if u is None:
                io.err("No files found for %s.\n" % n)
                status = 1
            else:
                yield "# %s\n%s" % (u["path"], u["text"] if u["text"].endswith("\n") else u["text"] + "\n")
        return status
    if verb == "show":
        for n in names or ["raspberrypi"]:
            u = load(n)
            active, sub, pid, since, code, result, restarts = state(n)
            all_ = [("Id", n), ("Description", first(u, "Unit.Description", n) if u else n), ("LoadState", "loaded" if u else "not-found"), ("ActiveState", active if u else "inactive"), ("SubState", sub if u else "dead"),
                    ("UnitFileState", enabled(n, u) if u else ""), ("MainPID", str(pid if active == "active" and sub == "running" else 0)), ("ExecMainPID", str(pid)), ("ExecMainCode", "0" if code == "" else "2" if _init.killed(int(code)) else "1"),
                    ("ExecMainStatus", str(int(code or 0) - (128 if _init.killed(int(code or 0)) else 0))),
                    ("NRestarts", str(restarts)), ("Result", result or "success"), ("FragmentPath", u["path"] if u else ""), ("Restart", first(u, "Service.Restart", "no") if u else "no"),
                    ("Type", first(u, "Service.Type", "simple") if u else "simple"), ("User", first(u, "Service.User", "") if u else ""), ("WorkingDirectory", first(u, "Service.WorkingDirectory", "") if u else ""),
                    ("ActiveEnterTimestamp", time.strftime("%a %Y-%m-%d %H:%M:%S %Z", time.localtime(since)) if since and active == "active" else "")]
            yield "".join([(v if "--value" in flags else "%s=%s" % (k, v)) + "\n" for k, v in all_ if not props or k in props])
        return 0
    if verb in ("list-units", "list-unit-files"):
        only = []  # the states that are asked for; --failed is short for one of them
        for f in sorted(flags):
            if f.startswith("--state="):
                only += f.split("=", 1)[1].split(",")
        if "--failed" in flags:
            only.append("failed")
        pattern = args[1] if len(args) > 1 else None
        if verb == "list-unit-files":
            rows = [(n, enabled(n), "enabled" if enabled(n) != "static" else "-") for n in _units(pattern) if not only or enabled(n) in only]
            w = max([len(r[0]) for r in rows] + [9])
            body = "".join(["%s %-8s %s\n" % (r[0].ljust(w), r[1], r[2]) for r in rows])
            yield body if "--no-legend" in flags else "%s STATE    PRESET\n" % "UNIT FILE".ljust(w) + body + "\n%d unit files listed.\n" % len(rows)
            return 0
        everything = "--all" in flags or "-a" in flags
        rows = []
        for n in _units(pattern):
            active, sub = state(n)[:2]
            if (active in only or sub in only) if only else (active != "inactive" or everything):  # (asked for by its state, a unit is shown also when nothing of it runs)
                rows.append((n, active, sub, first(load(n), "Unit.Description", n)))
        # Every column is as wide as what stands in it, as systemctl has it.
        w, wl = max([len(r[0]) for r in rows] + [4]), 6 if rows else 4
        wa, ws = max([len(r[1]) for r in rows] + [6]), max([len(r[2]) for r in rows] + [3])
        if "--no-legend" in flags:  # (the rows alone, for a script that counts or reads them)
            yield "".join(["%s %s loaded %s %s %s\n" % ("\u25cf" if r[1] == "failed" else " ", r[0].ljust(w), r[1].ljust(wa), r[2].ljust(ws), r[3]) for r in rows])
            return 0
        out = "  %s %s %s %s DESCRIPTION\n" % ("UNIT".ljust(w), "LOAD".ljust(wl), "ACTIVE".ljust(wa), "SUB".ljust(ws))
        out += "".join(["%s %s loaded %s %s %s\n" % ("\u25cf" if r[1] == "failed" else " ", r[0].ljust(w), r[1].ljust(wa), r[2].ljust(ws), r[3]) for r in rows])
        if rows:
            out += ("\nLegend: LOAD   \u2192 Reflects whether the unit definition was properly loaded.\n        ACTIVE \u2192 The high-level unit activation state, i.e. generalization of SUB.\n"
                    "        SUB    \u2192 The low-level unit activation state, values depend on unit type.\n")
        out += "\n%d loaded units listed." % len(rows)
        if everything or "inactive" in only:
            out += "\nTo show all installed unit files use 'systemctl list-unit-files'.\n"
        elif not only:
            out += " Pass --all to see loaded but inactive units, too.\nTo show all installed unit files use 'systemctl list-unit-files'.\n"
        else:
            out += "\n"
        yield out
        return 0
    if verb == "is-system-running":
        bad = [n for n in _units() if state(n)[0] == "failed"]
        yield "degraded\n" if bad else "running\n"
        return 1 if bad else 0
    if verb == "reset-failed":
        for n in names or _units():
            if state(n)[0] == "failed":
                _linux.note("unit:" + n, "")
        return 0
    if verb in ("edit", "mask", "unmask", "isolate", "set-default", "get-default", "suspend", "hibernate", "rescue"):
        if verb == "get-default":
            yield "multi-user.target\n"
            return 0
        raise Failed("systemctl %s: (this is not in the lab's Raspberry Pi. A unit file is written like any other file: with the lab's editor, or in this terminal with  sudo tee /etc/systemd/system/NAME.service)" % verb, 1)
    raise Failed("Unknown command verb '%s'." % verb, 1)
)py" R"py(def t_service(sh, argv, io):
    args = argv[1:]
    if args[:1] == ["--status-all"]:
        yield "".join([" [ %s ]  %s\n" % ("+" if state(n)[0] == "active" else "-", n[:-8]) for n in _units()])
        return 0
    if len(args) < 2:
        raise Failed("Usage: service < option > | --status-all | [ service_name [ command | --full-restart ] ]", 1)
    status = yield from t_systemctl(sh, ["systemctl", args[1], args[0]], io)
    return status
def _when(text, now):  # --since and --until: s since 1970, or None
    text = text.strip().lower()
    m = re.fullmatch(r"-?\s*(\d+\.?\d*)\s*(s|sec|second|seconds|m|min|minute|minutes|h|hour|hours|d|day|days)(\s+ago)?", text)
    if m:
        return now - float(m.group(1)) * {"s": 1, "m": 60, "h": 3600, "d": 86400}[m.group(2)[0]]
    day = now - now % 86400
    if text in ("today", "yesterday", "tomorrow", "now"):
        return {"today": day, "yesterday": day - 86400, "tomorrow": day + 86400, "now": now}[text]
    m = re.fullmatch(r"(?:(\d{4})-(\d\d)-(\d\d))?\s*(?:(\d\d?):(\d\d)(?::(\d\d))?)?", text)
    if m and (m.group(1) or m.group(4)):
        import datetime
        d = datetime.datetime(int(m.group(1)), int(m.group(2)), int(m.group(3))) if m.group(1) else datetime.datetime.fromtimestamp(day)
        base = (d - datetime.datetime(1970, 1, 1)).total_seconds()
        return base + int(m.group(4) or 0) * 3600 + int(m.group(5) or 0) * 60 + int(m.group(6) or 0)
    return None
def t_journalctl(sh, argv, io):
    given, boot, skip = [], 0, False
    for k, a in enumerate(argv[1:]):  # -n alone means ten lines; -b may have a number after it: which start of the system
        if skip:
            skip = False
            continue
        m = re.fullmatch(r"(?:-b|--boot=)([+-]?\d+)", a)
        if m or (a in ("-b", "--boot") and k + 2 < len(argv) and re.fullmatch(r"[+-]?\d+", argv[k + 2])):
            boot, skip = int(m.group(1) if m else argv[k + 2]), not m
            given.append("-b")
            continue
        given.append(a)
        if a in ("-n", "--lines") and not (k + 2 < len(argv) and re.fullmatch(r"\+?\d+|all", argv[k + 2])):
            given.append("10")
    o, names = options("journalctl", given, "fbexrkaqm", "unotpSUg", {"--unit": "u", "--lines": "n", "--follow": "f", "--boot": "b", "--reverse": "r", "--output": "o", "--no-pager": "N", "--pager-end": "e",
                                                                       "--dmesg": "k", "--identifier": "t", "--since": "S", "--until": "U", "--grep": "g", "--disk-usage": "D", "--list-boots": "L",
                                                                       "--no-hostname": "H", "--priority": "p", "--quiet": "q", "--catalog": "x", "--all": "a", "--no-tail": "T", "--utc": "Z",
                                                                       "--vacuum-time": "V", "--vacuum-size": "V", "--rotate": "R", "--flush": "R", "--system": "a", "--merge": "m"})
    if "k" in o:
        raise Failed("journalctl: (the lab's journal holds what the services say; for the kernel's lines try  dmesg)", 1)
    band = None  # -p err: the lines that are at least so grave; -p warning..notice: those between the two
    if "p" in o:
        ends = o["p"].split("..") if ".." in o["p"] else [o["p"]]
        marks = [_level(e) for e in ends]
        if len(ends) == 1 and marks[0] is None:
            raise Failed("Unknown log level %s" % o["p"], 1)
        if len(ends) != 2 and len(ends) != 1 or None in marks:
            raise Failed("Failed to parse log level range %s" % o["p"], 1)
        band = (0, marks[0]) if len(marks) == 1 else (min(marks), max(marks))
    rows = journal()
    if "D" in o:
        try:
            size = os.stat(JOURNAL).st_size
        except OSError:
            size = 0
        yield "Archived and active journals take up %.1f%s in the file system.\n" % ((size / 1024.0, "K") if size < 1 << 20 else (size / 1048576.0, "M"))
        return 0
    if "V" in o or "R" in o:
        if not sh.root:
            raise Failed("Failed to %s: Access denied" % ("rotate" if "R" in o else "vacuum"), 1)
        if "V" in o:
            try:
                f = open(JOURNAL, "w")
                f.close()
            except OSError:
                pass
            yield "Vacuuming done, freed %.1fK of archived journals from /var/log/journal.\n" % (sum([len(r[4]) + 40 for r in rows]) / 1024.0)
        return 0
    boots = [k for k, r in enumerate(rows) if r[1] == "-- boot --"]
    if "L" in o:
        out = "IDX BOOT ID                          FIRST ENTRY                 LAST ENTRY\n"
        for n, k in enumerate(boots):
            end = (boots[n + 1] if n + 1 < len(boots) else len(rows)) - 1
            f = lambda t: time.strftime("%a %Y-%m-%d %H:%M:%S %Z", time.localtime(t))
            out += "%3d %s %s %s\n" % (n - len(boots) + 1, _init.ident(rows[k][0]), f(rows[k][0]), f(rows[end][0]))
        yield out if boots else "No boots found.\n"
        return 0
    if "b" in o and boots:  # 0: this start, -1: the one before; 1: the first that the journal knows
        at = boot - 1 if boot > 0 else len(boots) - 1 + boot
        if not 0 <= at < len(boots):
            raise Failed("Data from the specified boot (%+d) is not available: No such boot ID in journal" % boot, 1)
        rows = rows[boots[at]:boots[at + 1] if at + 1 < len(boots) else len(rows)]
    units = [full(u) for u in o.get("+u", [])]
    for n in names:  # _PID=123, _SYSTEMD_UNIT=x.service
        m = re.fullmatch(r"(_PID|_SYSTEMD_UNIT|SYSLOG_IDENTIFIER|_COMM)=(.*)", n)
        if not m:
            raise Failed("Failed to add match '%s': Invalid argument" % n, 1)
        rows = [r for r in rows if r[1] == "-- boot --" or (str(r[3]) == m.group(2) if m.group(1) == "_PID" else r[1] == m.group(2) if m.group(1) == "_SYSTEMD_UNIT" else r[2] == m.group(2))]
    now = time.time()
    for key, later in (("S", True), ("U", False)):
        if key in o:
            t = _when(o[key], now)
            if t is None:
                raise Failed("Failed to parse timestamp: %s" % o[key], 1)
            rows = [r for r in rows if (r[0] >= t) == later]
    def fits(r):
        if r[1] == "-- boot --":
            return not units and "t" not in o and "g" not in o
        if units and r[1] not in units:
            return False
        if band is not None and not band[0] <= r[5] <= band[1]:
            return False
        if "t" in o and r[2] != o["t"]:
            return False
        if "g" in o and re.search(o["g"], r[4], re.I if o["g"] == o["g"].lower() else 0) is None:
            return False
        return True
    how, host = o.get("o", "short"), _host()
    if how not in ("short", "cat", "short-iso", "short-iso-precise", "short-precise", "short-unix", "with-unit"):
        raise Failed("Unknown output format '%s'." % how, 1)
    def text(rs, count):
        out, k = [], count
        for r in rs:
            if r[1] == "-- boot --":
                if k:
                    out.append("-- Boot %s --" % _init.ident(r[0]))
            else:
                out.append(shown(r, how, host))
            k += 1
        return "".join([x + "\n" for x in out])
    fit = [r for r in rows if fits(r)]
    if "n" in o or "f" in o or "e" in o:
        n = 10 if o.get("n") in (None, True) and "e" not in o else 1000 if o.get("n") in (None, True) else whole("journalctl", o["n"]) if o["n"] != "all" else len(fit)
        fit = fit[len(fit) - n:] if n < len(fit) else fit
    if "r" in o:
        fit = fit[::-1]
    if not [r for r in fit if r[1] != "-- boot --"] and "f" not in o:
        if "q" not in o:
            yield "-- No entries --\n"
        return 0 if "g" not in o else 1
    yield text(fit, 0 if fit and fit[0][1] == "-- boot --" else 1)
    if "f" in o:  # what comes from now on, until Ctrl+C
        seen = len(journal())
        while True:
            time.sleep(0.1)
            all_ = journal()
            if len(all_) > seen:
                new = [r for r in all_[seen:] if fits(r)]
                seen = len(all_)
                if new:
                    yield text(new, 1)
            elif len(all_) < seen:
                seen = len(all_)
    return 0
def t_logger(sh, argv, io):
    o, names = options("logger", argv[1:], "is", "tp", {"--tag": "t", "--priority": "p", "--stderr": "s"})
    text = " ".join(names) if names else io.inp.read()
    kinds = ("kern", "user", "mail", "daemon", "auth", "syslog", "lpr", "news", "uucp", "cron", "authpriv", "ftp")
    kind, level = 1, 5  # (user.notice, unless -p says it)
    if "p" in o:
        parts = o["p"].rsplit(".", 1)
        if len(parts) == 2:
            local = re.fullmatch(r"local([0-7])", parts[0])
            if parts[0] not in kinds and not local:
                raise Failed("logger: unknown facility name: %s" % o["p"], 1)
            kind = 16 + int(local.group(1)) if local else kinds.index(parts[0])
        level = _level(parts[-1], True)
        if level is None:
            raise Failed("logger: unknown priority name: %s" % o["p"], 1)
    try:
        os.makedirs("/var/log/journal", exist_ok=True)
    except OSError:
        pass
    was = _linux.root(True)
    try:
        s = _linux.file(JOURNAL, "session-1.scope\t%s\t%d" % (o.get("t") or ("root" if sh.root else "pi"), _linux.me()[0]))
        _linux.write(s, "".join([("" if level == 6 else "<%d>" % level) + l + "\n" for l in text.rstrip("\n").split("\n")]))
        _linux.shut(s)
    finally:
        _linux.root(was)
    if "s" in o:
        io.err("<%d>%s %s: %s\n" % (kind * 8 + level, time.strftime("%b %e %H:%M:%S"), o.get("t") or "pi", text.rstrip("\n")))
    if False:
        yield ""
    return 0
)py" R"py(def _table(user):
    return CRON + "/" + user
def t_crontab(sh, argv, io):
    o, names = options("crontab", argv[1:], "lrei", "u", {})
    user = o.get("u") or ("root" if sh.root else "pi")
    if user not in ("pi", "root"):
        raise Failed("crontab: user `%s' unknown" % user, 1)
    if user != ("root" if sh.root else "pi") and not sh.root:
        raise Failed("must be privileged to use -u", 1)
    path = _table(user)
    was = _linux.root(True)  # (the tables lie where only the system may write: crontab is allowed to, as on a real system)
    try:
        if "l" in o:
            if not os.path.exists(path):
                raise Failed("no crontab for %s" % user, 1)
            yield sh.slurp(path)
            return 0
        if "r" in o:
            if not os.path.exists(path):
                raise Failed("no crontab for %s" % user, 1)
            os.remove(path)
            if _linux.notes("unit-read:") or _linux.post(1, "ask 0 cron "):
                pass
            return 0
        if "e" in o:
            raise Failed("crontab: (the lab's terminal has no editor. Write the table into a file and hand it over:  crontab jobs.txt   or add a line to what is there:  (crontab -l 2>/dev/null; echo \"@reboot python3 /home/pi/x.py\") | crontab - )", 1)
        if not names:
            raise Failed("crontab: usage error: file name or - (for stdin) must be specified\nusage:\tcrontab [-u user] file\n\tcrontab [ -u user ] [ -i ] { -e | -l | -r }\n\t\t(default operation is replace, per 1003.2)\n"
                         "\t-e\t(edit user's crontab)\n\t-l\t(list user's crontab)\n\t-r\t(delete user's crontab)\n\t-i\t(prompt before deleting user's crontab)", 1)
        if names[0] == "-":
            text = io.inp.read()
        else:
            _linux.root(was)
            try:
                text = sh.slurp(sh.path(names[0]))
            except OSError as e:
                raise Failed("crontab: %s: %s" % (names[0], why(e)), 1)
            finally:
                _linux.root(True)
        bad = [k + 1 for k, l in enumerate(text.splitlines()) if l.strip() and not l.strip().startswith("#") and not re.match(r"[A-Za-z_][A-Za-z0-9_]*\s*=", l.strip()) and _init.cron_line(l) is None]
        if bad:
            raise Failed("\"%s\":%d: bad minute\nerrors in crontab file, can't install." % (names[0], bad[0]), 1)
        os.makedirs(CRON, exist_ok=True)
        f = open(path, "w")
        f.write(text if text.endswith("\n") or not text else text + "\n")
        f.close()
    finally:
        _linux.root(was)
    ask("cron")  # (cron looks at its tables again; its entries for a start of the system count from the next start)
    cut = [l for l in text.splitlines() if l.strip() and not l.strip().startswith("#") and _init.cron_line(l) is not None and _init.cron_command(_init.cron_line(l)[1])[1] is not None]
    if cut:  # a mistake that is easy to make, and that a real system accepts without a word
        io.err("(the lab: in a table of cron a %% ends the command, so this entry runs only  %s  - write \\%% where a per-cent sign is meant)\n" % _init.cron_command(_init.cron_line(cut[0])[1])[0].strip())
    return 0
def _down(sh, io, again, word):
    _linux.write(0, "\nBroadcast message from root@%s on tty1 (%s):\n\nThe system will %s now!\n\n" % (_host(), time.strftime("%a %Y-%m-%d %H:%M:%S %Z"), word))
    me = _linux.me()[0]
    if _linux.post(1, "ask %d down " % me):
        _linux.mail(1.0)
    was = _linux.root(True)  # systemd's last two lines: so the journal knows of this run of the system, even if no service has said a word in it
    try:
        os.makedirs("/var/log/journal", exist_ok=True)
        s = _linux.file(JOURNAL, "init.scope\tsystemd\t1")
        _linux.write(s, "Reached target %s.\nShutting down.\n" % {"reboot": "reboot.target - System Reboot", "halt": "halt.target - System Halt"}.get(word, "poweroff.target - System Power Off"))
        _linux.shut(s)
    except OSError:
        pass
    finally:
        _linux.root(was)
    for pid, parent, root, real, argv, began, inp, busy, group, helper, halted, cpu, share, threads in _linux.seen():  # everything that runs is asked to end, as on a real system
        if real and pid != me and pid != 1:
            _linux.kill(pid, 15)
    time.sleep(0.25)
    _linux.halt(again)
def t_shutdown(sh, argv, io):
    name, args = argv[0], argv[1:]
    if False:
        yield ""
    if name == "shutdown":
        if "-c" in args:
            pid = _linux.note("shutdown")
            if pid:
                _linux.kill(int(pid), 9)
                _linux.note("shutdown", "")
            return 0
        again = "-r" in args or "--reboot" in args
        times = [a for a in args if not a.startswith("-")]
        when = times[0] if times else "+1"
        if "-k" in args:
            return 0
    else:
        again, when = name == "reboot", "now"
        if "--help" in args or "-h" in args and name != "halt":
            yield "%s [OPTIONS...]\n\n%s the system.\n" % (name, {"reboot": "Reboot", "poweroff": "Power off", "halt": "Halt"}[name])
            return 0
    word = "reboot" if again else "halt" if name == "halt" else "power off"
    if when in ("now", "+0", "0"):
        _down(sh, io, again, word)
        return 0
    m = re.fullmatch(r"\+?(\d+)", when)
    c = re.fullmatch(r"(\d\d?):(\d\d)", when)
    if not m and not c:
        raise Failed("Failed to parse time specification: %s" % when, 1)
    wait = int(m.group(1)) * 60.0 if m else ((int(c.group(1)) * 3600 + int(c.group(2)) * 60 - time.time() % 86400) % 86400)
    pid = _linux.spawn(["bash", "-c", "sleep %d; %s" % (wait, "reboot" if again else name if name != "shutdown" else "poweroff")], "import _bash\n_bash.main()\n", -1, -1, -1, "/", None, 0, 1, 0, True)
    if isinstance(pid, int):
        _linux.note("shutdown", str(pid))
    io.err("%s scheduled for %s, use 'shutdown -c' to cancel.\n" % ("Reboot" if again else "Shutdown", time.strftime("%a %Y-%m-%d %H:%M:%S %Z", time.localtime(time.time() + wait))))
    return 0
def t_pigpiod(sh, argv, io):
    if not sh.root:
        raise Failed("+---------------------------------------------------------+\n|Sorry, you don't have permission to run this program.    |\n|Try running as root, e.g. precede the command with sudo. |\n+---------------------------------------------------------+", 1)
    _linux.note("unit:pigpiod.service", "\t".join(["active", "running", str(_linux.me()[0] + 400), "%.3f" % time.time(), "", "", "0"]))
    if False:
        yield ""
    return 0
TABLE = {"systemctl": _tool(t_systemctl), "service": _tool(t_service), "journalctl": _tool(t_journalctl), "logger": _tool(t_logger), "crontab": _tool(t_crontab), "shutdown": _tool(t_shutdown),
         "reboot": _tool(t_shutdown), "poweroff": _tool(t_shutdown), "halt": _tool(t_shutdown), "pigpiod": _tool(t_pigpiod)}
)py", nullptr},
    {"_toolp", kPi, R"py(
import os, re, time, _core, _linux
import _bashx
from _bashx import Failed, options, whole, why, quote, IO, Text, Terminal
# Commands of a Raspberry Pi for its pins, its buses and its own hardware.
def _tool(fn):
    def run(sh, argv, io):
        try:
            status = yield from fn(sh, argv, io)
        except Failed as e:
            io.err(e.text + "\n")
            status = e.status
        return status or 0
    return run
# What else each pin of the header can be, in the words of pinctrl's own tables: a Raspberry Pi 4 and a Zero 2 W have alt0 to alt5; the RP1 chip of a
# Raspberry Pi 5 has a0 to a8, of which a5 to a7 are the same three for every pin (they are filled in below).
_ALT4 = ("SDA0 SA5 PCLK SPI3_CE0_N TXD2 SDA6;SCL0 SA4 DE SPI3_MISO RXD2 SCL6;SDA1 SA3 LCD_VSYNC SPI3_MOSI CTS2 SDA3;SCL1 SA2 LCD_HSYNC SPI3_SCLK RTS2 SCL3;"
         "GPCLK0 SA1 DPI_D0 SPI4_CE0_N TXD3 SDA3;GPCLK1 SA0 DPI_D1 SPI4_MISO RXD3 SCL3;GPCLK2 SOE_N_SE DPI_D2 SPI4_MOSI CTS3 SDA4;SPI0_CE1_N SWE_N_SRW_N DPI_D3 SPI4_SCLK RTS3 SCL4;"
         "SPI0_CE0_N SD0 DPI_D4 I2CSL_CE_N TXD4 SDA4;SPI0_MISO SD1 DPI_D5 I2CSL_SDI_MISO RXD4 SCL4;SPI0_MOSI SD2 DPI_D6 I2CSL_SDA_MOSI CTS4 SDA5;SPI0_SCLK SD3 DPI_D7 I2CSL_SCL_SCLK RTS4 SCL5;"
         "PWM0_0 SD4 DPI_D8 SPI5_CE0_N TXD5 SDA5;PWM0_1 SD5 DPI_D9 SPI5_MISO RXD5 SCL5;TXD0 SD6 DPI_D10 SPI5_MOSI CTS5 TXD1;RXD0 SD7 DPI_D11 SPI5_SCLK RTS5 RXD1;"
         "- SD8 DPI_D12 CTS0 SPI1_CE2_N CTS1;- SD9 DPI_D13 RTS0 SPI1_CE1_N RTS1;PCM_CLK SD10 DPI_D14 SPI6_CE0_N SPI1_CE0_N PWM0_0;PCM_FS SD11 DPI_D15 SPI6_MISO SPI1_MISO PWM0_1;"
         "PCM_DIN SD12 DPI_D16 SPI6_MOSI SPI1_MOSI GPCLK0;PCM_DOUT SD13 DPI_D17 SPI6_SCLK SPI1_SCLK GPCLK1;SD0_CLK SD14 DPI_D18 SD1_CLK ARM_TRST SDA6;SD0_CMD SD15 DPI_D19 SD1_CMD ARM_RTCK SCL6;"
         "SD0_DAT0 SD16 DPI_D20 SD1_DAT0 ARM_TDO SPI3_CE1_N;SD0_DAT1 SD17 DPI_D21 SD1_DAT1 ARM_TCK SPI4_CE1_N;SD0_DAT2 - DPI_D22 SD1_DAT2 ARM_TDI SPI5_CE1_N;SD0_DAT3 - DPI_D23 SD1_DAT3 ARM_TMS SPI6_CE1_N")
_ALT0 = ("SDA0 SA5 PCLK AVEOUT_VCLK AVEIN_VCLK -;SCL0 SA4 DE AVEOUT_DSYNC AVEIN_DSYNC -;SDA1 SA3 LCD_VSYNC AVEOUT_VSYNC AVEIN_VSYNC -;SCL1 SA2 LCD_HSYNC AVEOUT_HSYNC AVEIN_HSYNC -;"
         "GPCLK0 SA1 DPI_D0 AVEOUT_VID0 AVEIN_VID0 ARM_TDI;GPCLK1 SA0 DPI_D1 AVEOUT_VID1 AVEIN_VID1 ARM_TDO;GPCLK2 SOE_N_SE DPI_D2 AVEOUT_VID2 AVEIN_VID2 ARM_RTCK;"
         "SPI0_CE1_N SWE_N_SRW_N DPI_D3 AVEOUT_VID3 AVEIN_VID3 -;SPI0_CE0_N SD0 DPI_D4 AVEOUT_VID4 AVEIN_VID4 -;SPI0_MISO SD1 DPI_D5 AVEOUT_VID5 AVEIN_VID5 -;"
         "SPI0_MOSI SD2 DPI_D6 AVEOUT_VID6 AVEIN_VID6 -;SPI0_SCLK SD3 DPI_D7 AVEOUT_VID7 AVEIN_VID7 -;PWM0 SD4 DPI_D8 AVEOUT_VID8 AVEIN_VID8 ARM_TMS;PWM1 SD5 DPI_D9 AVEOUT_VID9 AVEIN_VID9 ARM_TCK;"
         "TXD0 SD6 DPI_D10 AVEOUT_VID10 AVEIN_VID10 TXD1;RXD0 SD7 DPI_D11 AVEOUT_VID11 AVEIN_VID11 RXD1;FL0 SD8 DPI_D12 CTS0 SPI1_CE2_N CTS1;FL1 SD9 DPI_D13 RTS0 SPI1_CE1_N RTS1;"
         "PCM_CLK SD10 DPI_D14 I2CSL_SDA_MOSI SPI1_CE0_N PWM0;PCM_FS SD11 DPI_D15 I2CSL_SCL_SCLK SPI1_MISO PWM1;PCM_DIN SD12 DPI_D16 I2CSL_MISO SPI1_MOSI GPCLK0;"
         "PCM_DOUT SD13 DPI_D17 I2CSL_CE_N SPI1_SCLK GPCLK1;SD0_CLK SD14 DPI_D18 SD1_CLK ARM_TRST -;SD0_CMD SD15 DPI_D19 SD1_CMD ARM_RTCK -;SD0_DAT0 SD16 DPI_D20 SD1_DAT0 ARM_TDO -;"
         "SD0_DAT1 SD17 DPI_D21 SD1_DAT1 ARM_TCK -;SD0_DAT2 TE0 DPI_D22 SD1_DAT2 ARM_TDI -;SD0_DAT3 TE1 DPI_D23 SD1_DAT3 ARM_TMS -")
_ALT5 = ("SPI0_SIO3 DPI_PCLK TXD1 SDA0 - SPI2_CE0;SPI0_SIO2 DPI_DE RXD1 SCL0 - SPI2_SIO1;SPI0_CE3 DPI_VSYNC CTS1 SDA1 IR_RX0 SPI2_SIO0;SPI0_CE2 DPI_HSYNC RTS1 SCL1 IR_TX0 SPI2_SCLK;"
         "GPCLK0 DPI_D0 TXD2 SDA2 RI0 SPI3_CE0;GPCLK1 DPI_D1 RXD2 SCL2 DTR0 SPI3_SIO1;GPCLK2 DPI_D2 CTS2 SDA3 DCD0 SPI3_SIO0;SPI0_CE1 DPI_D3 RTS2 SCL3 DSR0 SPI3_SCLK;"
         "SPI0_CE0 DPI_D4 TXD3 SDA0 - SPI4_CE0;SPI0_MISO DPI_D5 RXD3 SCL0 - SPI4_SIO0;SPI0_MOSI DPI_D6 CTS3 SDA1 - SPI4_SIO1;SPI0_SCLK DPI_D7 RTS3 SCL1 - SPI4_SCLK;"
         "PWM0_CHAN0 DPI_D8 TXD4 SDA2 AAUD_LEFT SPI5_CE0;PWM0_CHAN1 DPI_D9 RXD4 SCL2 AAUD_RIGHT SPI5_SIO1;PWM0_CHAN2 DPI_D10 CTS4 SDA3 TXD0 SPI5_SIO0;PWM0_CHAN3 DPI_D11 RTS4 SCL3 RXD0 SPI5_SCLK;"
         "SPI1_CE2 DPI_D12 DSI0_TE_EXT - CTS0 -;SPI1_CE1 DPI_D13 DSI1_TE_EXT - RTS0 -;SPI1_CE0 DPI_D14 I2S0_SCLK PWM0_CHAN2 I2S1_SCLK GPCLK1;SPI1_MISO DPI_D15 I2S0_WS PWM0_CHAN3 I2S1_WS -;"
         "SPI1_MOSI DPI_D16 I2S0_SDI0 GPCLK0 I2S1_SDI0 -;SPI1_SCLK DPI_D17 I2S0_SDO0 GPCLK1 I2S1_SDO0 -;SD0_CLK DPI_D18 I2S0_SDI1 SDA3 I2S1_SDI1 -;SD0_CMD DPI_D19 I2S0_SDO1 SCL3 I2S1_SDO1 -;"
         "SD0_DAT0 DPI_D20 I2S0_SDI2 - I2S1_SDI2 SPI2_CE1;SD0_DAT1 DPI_D21 I2S0_SDO2 MIC_CLK I2S1_SDO2 SPI3_CE1;SD0_DAT2 DPI_D22 I2S0_SDI3 MIC_DAT0 I2S1_SDI3 SPI5_CE1;"
         "SD0_DAT3 DPI_D23 I2S0_SDO3 MIC_DAT1 I2S1_SDO3 SPI1_CE1")
HEADER = [None, "3v3", "5v", 2, "5v", 3, "gnd", 4, 14, "gnd", 15, 17, 18, 27, "gnd", 22, 23, "3v3", 24, 10, "gnd", 9, 25, 11, 8, "gnd", 7, 0, 1, 5, "gnd", 6, 12, 13, "gnd", 19, 16, 26, 20, "gnd", 21]
def five():
    return _core.board() == "PI5"
def alts(g):  # what a pin can be: a0, a1, ...
    if five():
        row = _ALT5.split(";")[g].split()
        return row[:5] + ["SYS_RIO0%d" % g, "PROC_RIO0%d" % g, "PIO%d" % g, row[5]]
    return (_ALT0 if _core.board() == "PIZERO" else _ALT4).split(";")[g].split()
def usual():  # what the pins of the buses are while no program has taken them: the lab's I2C, SPI and serial port are switched on
    if five():
        return {2: ("a3", "SDA1"), 3: ("a3", "SCL1"), 9: ("a0", "SPI0_MISO"), 10: ("a0", "SPI0_MOSI"), 11: ("a0", "SPI0_SCLK"), 14: ("a4", "TXD0"), 15: ("a4", "RXD0")}
    return {2: ("a0", "SDA1"), 3: ("a0", "SCL1"), 9: ("a0", "SPI0_MISO"), 10: ("a0", "SPI0_MOSI"), 11: ("a0", "SPI0_SCLK"), 14: ("a5", "TXD1"), 15: ("a5", "RXD1")}
def name(g):  # as the board's own description calls the line
    return ("ID_SDA", "ID_SCL")[g] if g < 2 else "GPIO%d" % g
def label(g):  # and as pinctrl shows it
    return "%s/GPIO%d" % (name(g), g) if g < 2 else name(g)
def chips():  # every chip of the board with lines: the first one has those of the header
    if five():
        return [("gpiochip0", "pinctrl-rp1", 54), ("gpiochip10", "gpio-brcmstb@107d508500", 32), ("gpiochip11", "gpio-brcmstb@107d508520", 4), ("gpiochip12", "gpio-brcmstb@107d517c00", 17),
                ("gpiochip13", "gpio-brcmstb@107d517c20", 6)]
    return [("gpiochip0", "pinctrl-bcm2835", 54)] if _core.board() == "PIZERO" else [("gpiochip0", "pinctrl-bcm2711", 58), ("gpiochip1", "raspberrypi-exp-gpio", 8)]
def chip():
    return chips()[0][1:]
def lines(text, header=False):  # "17", "4,17", "18-21", "GPIO17": [(the number that is shown, the GPIO; with -p the place, and what is there if that is no GPIO)]
    out = []
    for part in text.split(","):
        part = part.strip()
        m = re.fullmatch(r"(\d+)(?:-(\d+))?", part)
        if not m:
            g = [k for k in range(28) if part in (name(k), "GPIO%d" % k)]
            if not g:
                raise Failed("Unknown GPIO \"%s\"" % part, 1)
            out.append((HEADER.index(g[0]) if header else g[0], g[0]))
            continue
        a, b = int(m.group(1)), int(m.group(2) or m.group(1))
        for k in range(a, b + 1):
            if header and not 1 <= k <= 40 or k >= chip()[1]:
                raise Failed("Unknown GPIO \"%s\"" % part, 1)
            if not header and k > 27:
                raise Failed("pinctrl: (GPIO %d belongs to the board itself: the lab's Raspberry Pi has the GPIOs of its header, 0 to 27)" % k, 1)
            out.append((k, HEADER[k] if header else k))
    return out
def state(g):  # what pinctrl says of a pin: (short, drive, pull, level: None where the pin takes nothing in, long)
    mode, pull, high, level = _linux.pin(g)
    start = "pu" if g < 9 else "pd"  # the pull that it has when the computer starts
    pull, u = ("pn", "pu", "pd")[pull], usual()
    if mode in (2, 3):  # (making a pin an output leaves its pull alone: it still has the one that it started with)
        return "op", "dh" if (high if mode == 2 else level) else "dl", start, level, "output"
    if mode in (0, 5, 6) and g in u:
        return u[g][0], "  ", start, level, u[g][1]
    if mode == 0 and g in (7, 8):  # the two lines that choose a part on the SPI bus: both wait high
        return "op", "dh", pull, True, "output"
    if mode == 0 and five() and g > 1 and pull == start:  # a Raspberry Pi 5 leaves a pin that nothing has asked for without a function, and without its input
        return "no", "  ", pull, None, "none"
    return "ip", "  ", pull, level, "input"
def shown(num, g):  # one line of pinctrl
    fsel, drive, pull, level, func = state(g)
    return "%2d: %2s %s %s | %s // %s = %s\n" % (num, fsel, drive, pull, "--" if level is None else "hi" if level else "lo", label(g), func)
def t_pinctrl(sh, argv, io):
    args, header = argv[1:], False
    while args and args[0].startswith("-"):
        a = args.pop(0)
        if a == "-p":
            header = True
        elif a in ("-h", "--help"):
            args = ["help"]
            break
        elif a not in ("-v", "-e"):
            raise Failed("Unknown option '%s' - try \"pinctrl help\"" % a, 1)
    verb = args.pop(0) if args and args[0] in ("get", "set", "poll", "funcs", "lev", "help") else "get"
    if verb == "help":
        yield ("pinctrl shows and sets what the pins of the header are: (the lab's own summary)\n  pinctrl [-p] [get [GPIO]]          what each pin is set to, its pull and its level\n"
               "  pinctrl [-p] set GPIO [options]    ip: input  op: output  pu pd pn: pull up, down, none  dh dl: drive high, low\n  pinctrl [-p] lev [GPIO]            its level, 1 or 0\n"
               "  pinctrl [-p] poll GPIO             every change of its level, until Ctrl+C\n  pinctrl funcs [GPIO]               what else a pin can be (a0 to a5; on a Raspberry Pi 5 a0 to a8)\n"
               "GPIO is a number (17), several (17,22) or a range (18-21); with -p the numbers are the places on the header.\nWhat set does stays until a program sets the pin anew.\n")
        return 0
    if len(args) > (2 if verb == "set" else 1) and verb in ("get", "funcs"):
        raise Failed("Too many arguments", 1)
    if verb == "set":
        if not args:
            raise Failed("Need GPIO number to set", 1)
        if len(args) < 2:
            raise Failed("Need a function or pull to set", 1)
        which = lines(args[0], header)
        fsel, pull, drive = None, None, None
        for o in args[1:]:
            if o in ("ip", "op", "no") or re.fullmatch(r"a[0-8]", o):
                fsel = o
            elif o in ("pu", "pd", "pn"):
                pull = {"pn": 0, "pu": 1, "pd": 2}[o]
            elif o in ("dh", "dl"):
                drive = o == "dh"
            else:
                raise Failed("Unknown argument \"%s\"" % o, 1)
        for num, g in which:
            if not isinstance(g, int):
                raise Failed("Pin %d cannot be set" % num, 1)
            mode, was, high, level = _linux.pin(g)
            if fsel is not None and fsel[0] == "a" and not (g in usual() and usual()[g][0] == fsel):
                raise Failed("pinctrl: (in the lab a pin is given to a bus when a library asks for it, so %s cannot be set by hand here)" % fsel, 1)
            kind = fsel if fsel is not None else "op" if mode in (2, 3) else "ip" if mode == 1 else None
            if drive is not None and kind != "op":
                raise Failed("Can't set pin value, not an output", 1)
            if kind == "op":
                _linux.pin(g, 2, 1 if (drive if drive is not None else high) else 0)
            elif kind == "ip":
                _linux.pin(g, 1, pull if pull is not None else was)
            elif kind is not None:
                _linux.pin(g, 0)
            elif pull is not None:
                _linux.pin(g, 1, pull)
        time.sleep(0.0001)  # (the wire needs a moment to follow: whoever looks at it next sees the new level)
        return 0
    if verb == "poll" and not args:
        raise Failed("Need GPIO number to poll", 1)
    which = lines(args[0], header) if args else ([(k, g) for k, g in enumerate(HEADER) if k] if header else [(g, g) for g in range(28)])
    if verb == "lev":
        levels = [state(g)[3] if isinstance(g, int) else None for num, g in which]
        yield " ".join(["-" if v is None else "%d" % (1 if v else 0) for v in levels]) + "\n"
    elif verb == "funcs":
        yield "".join(["%d, %s, %s\n" % (g, label(g), ", ".join(alts(g))) for num, g in which if isinstance(g, int)])
    elif verb == "poll":
        was, since = {}, None
        while True:  # until Ctrl+C
            for num, g in which:
                now = isinstance(g, int) and state(g)[3] is not False  # (the real one takes a pin without an input for high, and so does this)
                if was.get(num) != now:
                    if since is not None:
                        yield "+%dus\n" % int((_linux.up() - since) * 1e6 + 0.5)
                        since = None
                    was[num] = now
                    yield "%2d: %s // %s\n" % (num, "hi" if now else "lo", label(g) if isinstance(g, int) else g)
            if since is None:
                since = _linux.up()
            time.sleep(0.0005)
    else:
        yield "".join([shown(num, g) if isinstance(g, int) else "%2d: %s\n" % (num, g) for num, g in which])
    return 0
)py" R"py(def t_raspi_gpio(sh, argv, io):
    io.err("raspi-gpio is deprecated - use `pinctrl` instead.\n")
    status = yield from t_pinctrl(sh, ["pinctrl"] + argv[1:], io)
    return status
# ---- The tools of libgpiod (version 2)
def _chip(o, tool):  # what was given after -c: the lab has the chip with the lines of the header
    c = o.get("c")
    if c is None:
        return None
    short = c.replace("/dev/", "")
    short = "gpiochip" + short if short.isdigit() else short
    if short == "gpiochip0" or (short == "gpiochip4" and five()):  # (a Raspberry Pi 5 still answers to the number that its header had at first)
        return c
    if [1 for row in chips() if row[0] == short]:
        raise Failed("%s: (%s belongs to the board itself: the lab has the chip with the lines of the header, gpiochip0)" % (tool, short), 1)
    raise Failed("%s: cannot find GPIO chip character device '%s'" % (tool, c), 1)
def _line(text, tool, c):  # the line that is meant: by its name, and after -c by its number as well
    if c is not None and text.isdigit():
        g = int(text)
        if g >= chip()[1]:
            raise Failed("%s: offset %s is out of range on chip '%s'" % (tool, text, c), 1)
        if g > 27:
            raise Failed("%s: (line %d belongs to the board itself: the lab has the lines of the header, 0 to 27)" % (tool, g), 1)
        return g
    g = [k for k in range(28) if name(k) == text]
    if not g:
        raise Failed("%s: cannot find line '%s'" % (tool, text), 1)
    return g[0]
def _bias(o, tool):
    b = o.get("b")
    if b in (None, "as-is"):
        return None
    if b not in ("pull-up", "pull-down", "disabled"):
        raise Failed("%s: invalid bias: %s" % (tool, b), 1)
    return {"disabled": 0, "pull-up": 1, "pull-down": 2}[b]
def _hold(g, who, more=""):  # this command has the line, as long as it runs
    _linux.note("gpio:%d" % g, "%s\t%d\t%s" % (who, _linux.me()[0], more) if who else "")
def _held(g):  # who has the line, and what more the list of the lines says of that: a command of libgpiod notes it; a library of Python takes it through lgpio, "lg"
    who, tab, rest = (_linux.note("gpio:%d" % g) or "").partition("\t")
    pid, tab, more = rest.partition("\t")
    if who and pid.isdigit() and [1 for row in _linux.seen() if row[0] == int(pid)]:
        return who, more
    by = _linux.holder(g)
    if not by:
        return "", ""
    mode, pull, high, level = _linux.pin(g)  # (such a library says which pull it wants at every input, also if that is none)
    return "lg", (" bias=%s" % ("disabled", "pull-up", "pull-down")[pull] if mode == 1 else "") + ("", " edges=rising", " edges=falling", " edges=both")[by[1]]
def _free(which, tool, said):  # another program has one of the lines: the system gives it to nobody else
    if [1 for g in which if _held(g)[0]]:
        raise Failed("%s: %s: Device or resource busy" % (tool, said), 1)
def t_gpiodetect(sh, argv, io):
    rows, status = [], 0
    for a in argv[1:]:
        short = a.replace("/dev/", "")
        short = "gpiochip" + short if short.isdigit() else short
        found = [row for row in chips() if row[0] == short]
        if not found:
            io.err("gpiodetect: cannot find GPIO chip character device '%s'\n" % a)
            status = 1
        rows += found
    yield "".join(["%s [%s] (%d lines)\n" % row for row in (rows if argv[1:] else chips())])
    return status
def t_gpioinfo(sh, argv, io):
    o, names = options("gpioinfo", argv[1:], "su", "c", {"--chip": "c", "--strict": "s", "--unquoted": "u"})
    c = _chip(o, "gpioinfo")
    which = [_line(n, "gpioinfo", c) for n in names] or list(range(28))
    out = "gpiochip0 - %d lines:\n" % chip()[1] if not names else ""
    for g in which:
        mode, pull, high, level = _linux.pin(g)
        who, more = _held(g)
        way = "output" if mode in (2, 3) or (mode == 0 and g in (7, 8)) else "input"
        text = way + more + (" consumer=%s" % (who if "u" in o else '"%s"' % who) if who else "")  # (of a pull the system knows only what the line's holder has asked it for)
        called = name(g) if "u" in o else '"%s"' % name(g)
        out += ("\tline %3d:\t%-16s\t%s\n" % (g, called, text)) if not names else ("gpiochip0 %d\t%-16s\t%s\n" % (g, called, text))
    if not names:
        out += "\t(lines 28 to %d%s belong to the board itself: the lab leaves them out)\n" % (chip()[1] - 1, " and the other chips" if len(chips()) > 1 else "")
    yield out
    return 0
def t_gpioget(sh, argv, io):
    o, names = options("gpioget", argv[1:], "alnsu", "cbp", {"--chip": "c", "--as-is": "a", "--active-low": "l", "--bias": "b", "--numeric": "n", "--hold-period": "p", "--strict": "s",
                                                             "--unquoted": "u"})
    c = _chip(o, "gpioget")
    if not names:
        raise Failed("gpioget: at least one GPIO line must be specified", 1)
    if "a" in o and "b" in o:
        raise Failed("gpioget: can't combine as-is with bias", 1)
    bias, out = _bias(o, "gpioget"), []
    which = [_line(n, "gpioget", c) for n in names]
    _free(which, "gpioget", "unable to request lines")
    for k in range(len(names)):
        g = which[k]
        mode, pull, high, level = _linux.pin(g)
        if "a" not in o and (mode != 1 or bias is not None):  # it asks for the line as an input, as the real one does
            _linux.pin(g, 1, bias if bias is not None else pull)
            time.sleep(0.0001)
            level = _linux.pin(g)[3]
        on = level != ("l" in o)
        out.append(("1" if on else "0") if "n" in o else ("%s=%s" if "u" in o else '"%s"=%s') % (names[k], "active" if on else "inactive"))
    yield " ".join(out) + "\n"
    return 0
def _period(text, tool):
    m = re.fullmatch(r"(\d+\.?\d*)(us|ms|s|m|)", text)
    if not m:
        raise Failed("%s: invalid period: %s" % (tool, text), 1)
    return float(m.group(1)) * {"us": 1e-6, "ms": 0.001, "": 0.001, "s": 1.0, "m": 60.0}[m.group(2)]
def t_gpioset(sh, argv, io):
    o, names = options("gpioset", argv[1:], "lzisu", "cbdptC", {"--chip": "c", "--active-low": "l", "--bias": "b", "--drive": "d", "--daemonize": "z", "--hold-period": "p", "--toggle": "t",
                                                               "--interactive": "i", "--consumer": "C", "--strict": "s", "--unquoted": "u"})
    c = _chip(o, "gpioset")
    if not names:
        raise Failed("gpioset: at least one GPIO line value must be specified", 1)
    if "d" in o and o["d"] not in ("push-pull", "open-drain", "open-source"):
        raise Failed("gpioset: invalid drive: %s" % o["d"], 1)
    if "z" in o or "i" in o:
        raise Failed("gpioset: (the lab's gpioset neither goes into the background by itself nor asks for commands: put & after it, or use -t)", 1)
    _bias(o, "gpioset")
    periods, wanted = [_period(p, "gpioset") for p in o["t"].split(",")] if "t" in o else [], []
    for n in names:
        line, eq, v = n.partition("=")
        if not eq or v not in ("0", "1", "on", "off", "active", "inactive", "true", "false"):
            raise Failed("gpioset: invalid line value: '%s'" % (v if eq else n), 1)
        wanted.append((line, (v in ("1", "on", "active", "true")) != ("l" in o)))
    sets = [(_line(line, "gpioset", c), v) for line, v in wanted]
    _free([g for g, v in sets], "gpioset", "unable to request lines on chip '/dev/gpiochip0'")
    for g, v in sets:
        _linux.pin(g, 2, 1 if v else 0)
        _hold(g, o.get("C", "gpioset"))
    try:
        if "p" in o:
            time.sleep(_period(o["p"], "gpioset"))
        k = 0
        while periods:  # until Ctrl+C, or until a period of 0 at the end of them ends it
            p = periods[k % len(periods)]
            if p == 0 and k % len(periods) == len(periods) - 1:
                return 0
            time.sleep(p)
            sets = [(g, not v) for g, v in sets]
            for g, v in sets:
                _linux.pin(g, 2, 1 if v else 0)
            k += 1
        while True:  # it holds the lines until it is ended: Ctrl+C
            time.sleep(3600.0)
    finally:
        for g, v in sets:
            _hold(g, "")
    if False:
        yield ""
    return 0
def t_gpiomon(sh, argv, io):
    o, names = options("gpiomon", argv[1:], "lqsu", "cbenpFCE", {"--chip": "c", "--active-low": "l", "--bias": "b", "--edges": "e", "--num-events": "n", "--debounce-period": "p", "--quiet": "q",
                                                                "--format": "F", "--consumer": "C", "--event-clock": "E", "--strict": "s", "--unquoted": "u"})
    c = _chip(o, "gpiomon")
    if not names:
        raise Failed("gpiomon: at least one GPIO line must be specified", 1)
    edges = o.get("e", "both")
    if edges not in ("both", "rising", "falling"):
        raise Failed("gpiomon: invalid edges: %s" % edges, 1)
    most = whole("gpiomon", o["n"]) if "n" in o else None
    bias, was = _bias(o, "gpiomon"), {}
    which = [_line(n, "gpiomon", c) for n in names]
    _free(which, "gpiomon", "unable to request lines on chip /dev/gpiochip0")
    for g in which:
        mode, pull, high, level = _linux.pin(g)
        if mode != 1 or bias is not None:
            _linux.pin(g, 1, bias if bias is not None else pull)
    time.sleep(0.0001)
    for g in which:
        was[g] = _linux.pin(g)[3]
        _hold(g, o.get("C", "gpiomon"), (" bias=%s" % o["b"] if bias is not None else "") + " edges=%s" % edges)
    seen = 0
    try:
        while most is None or seen < most:  # until Ctrl+C
            time.sleep(0.0002)
            for g in which:
                now = _linux.pin(g)[3]
                if now == was[g]:
                    continue
                was[g] = now
                rising = now != ("l" in o)
                if edges == "both" or (edges == "rising") == rising:
                    seen += 1
                    if "q" not in o:
                        called = name(g) if "u" in o else '"%s"' % name(g)
                        yield "%.9f\t%s\t%s%s\n" % (_linux.up(), "rising" if rising else "falling", "gpiochip0 %d " % g if c is not None else "", called)
                    if most is not None and seen >= most:
                        break
    finally:
        for g in which:
            _hold(g, "")
    return 0
# ---- I2C
)py" R"py(def _bus(text, tool):
    if text not in ("1", "i2c-1", "/dev/i2c-1"):
        raise Failed("Error: Could not open file `/dev/i2c-%s' or `/dev/i2c/%s': No such file or directory" % (text.replace("i2c-", ""), text.replace("i2c-", "")), 1)
    from smbus2 import SMBus
    return SMBus(1)
def _int(text, tool, what, low=0, high=255):
    try:
        v = int(text, 0)
    except ValueError:
        v = -1
    if not low <= v <= high:
        raise Failed("Error: %s invalid!" % what if v < 0 else "Error: %s out of range (0x%02x-0x%02x)!" % (what, low, high), 1)
    return v
def _sure(io, yes, text):  # without -y the real ones ask first
    if yes:
        return True
    io.err(text + "Continue? [Y/n] ")
    answer = io.inp.readline().strip().lower()
    if answer not in ("", "y", "yes"):
        io.err("Aborting on user request.\n")
        return False
    return True
def t_i2cdetect(sh, argv, io):
    o, names = options("i2cdetect", argv[1:], "yaqrlFV", "", {})
    if "l" in o:
        yield "i2c-1\ti2c       \t%-32s\tI2C adapter\n" % ("Synopsys DesignWare I2C adapter" if five() else "bcm2835 (i2c@7e804000)")
        return 0
    if "V" in o:
        io.err("i2cdetect version 4.4\n")
        return 0
    if not names:
        raise Failed("Error: No i2c-bus specified!\nUsage: i2cdetect [-y] [-a] [-q|-r] I2CBUS [FIRST LAST]\n       i2cdetect -F I2CBUS\n       i2cdetect -l\n  I2CBUS is an integer or an I2C bus name\n"
                     "  If provided, FIRST and LAST limit the probing range.", 1)
    bus = _bus(names[0], "i2cdetect")
    first, last = (_int(names[1], "i2cdetect", "FIRST argument", 0, 127), _int(names[2], "i2cdetect", "LAST argument", 0, 127)) if len(names) > 2 else (0 if "a" in o else 8, 127 if "a" in o else 0x77)
    if not _sure(io, "y" in o, "WARNING! This program can confuse your I2C bus, cause data loss and worse!\nI will probe file /dev/i2c-1.\nI will probe address range 0x%02x-0x%02x.\n" % (first, last)):
        return 0
    s = "     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\n"
    try:
        for row in range(0, 128, 16):
            s += "%02x: " % row
            for a in range(row, row + 16):
                if not first <= a <= last:
                    s += "   "
                    continue
                try:
                    bus.read_byte(a)
                    s += "%02x " % a
                except OSError:
                    s += "-- "
            s += "\n"
    finally:
        bus.close()
    yield s
    return 0
def t_i2cget(sh, argv, io):
    o, names = options("i2cget", argv[1:], "yfaV", "", {})
    if len(names) < 2:
        raise Failed("Usage: i2cget [-f] [-y] [-a] I2CBUS CHIP-ADDRESS [DATA-ADDRESS [MODE [LENGTH]]]\n  I2CBUS is an integer or an I2C bus name\n  ADDRESS is an integer (0x08 - 0x77, or 0x00 - 0x7f if -a is given)\n"
                     "  MODE is one of:\n    b (read byte data, default)\n    w (read word data)\n    c (write byte/read byte)\n    s (read SMBus block data)\n    i (read I2C block data)\n    Append p for SMBus PEC", 1)
    bus = _bus(names[0], "i2cget")
    addr = _int(names[1], "i2cget", "Chip address", 0 if "a" in o else 8, 127 if "a" in o else 0x77)
    reg = _int(names[2], "i2cget", "Data address") if len(names) > 2 else None
    mode = names[3] if len(names) > 3 else ("b" if reg is not None else "c")
    if not _sure(io, "y" in o, "WARNING! This program can confuse your I2C bus, cause data loss and worse!\nI will read from device file /dev/i2c-1, chip address 0x%02x, %s, using %s.\n" % (
                 addr, "current data\naddress" if reg is None else "data address\n0x%02x" % reg, {"b": "read byte data", "w": "read word data", "c": "read byte"}.get(mode[0], "read byte data"))):
        return 0
    try:
        if reg is None:
            yield "0x%02x\n" % bus.read_byte(addr)
        elif mode[0] == "w":
            yield "0x%04x\n" % bus.read_word_data(addr, reg)
        elif mode[0] == "c":
            bus.write_byte(addr, reg)
            yield "0x%02x\n" % bus.read_byte(addr)
        elif mode[0] == "i":
            n = _int(names[4], "i2cget", "Length", 1, 32) if len(names) > 4 else 32
            yield " ".join(["0x%02x" % b for b in bus.read_i2c_block_data(addr, reg, n)]) + "\n"
        else:
            yield "0x%02x\n" % bus.read_byte_data(addr, reg)
    except OSError:
        raise Failed("Error: Read failed", 2)
    finally:
        bus.close()
    return 0
def t_i2cset(sh, argv, io):
    o, names = options("i2cset", argv[1:], "yfarV", "m", {})
    if len(names) < 3:
        raise Failed("Usage: i2cset [-f] [-y] [-m MASK] [-r] [-a] I2CBUS CHIP-ADDRESS DATA-ADDRESS [VALUE] ... [MODE]\n  I2CBUS is an integer or an I2C bus name\n  ADDRESS is an integer (0x08 - 0x77, or 0x00 - 0x7f if -a is given)\n"
                     "  MODE is one of:\n    c (byte, no value)\n    b (byte data, default)\n    w (word data)\n    i (I2C block data)\n    s (SMBus block data)\n    Append p for SMBus PEC", 1)
    bus = _bus(names[0], "i2cset")
    addr = _int(names[1], "i2cset", "Chip address", 0 if "a" in o else 8, 127 if "a" in o else 0x77)
    reg = _int(names[2], "i2cset", "Data address")
    rest = names[3:]
    mode = rest.pop() if rest and re.fullmatch(r"[cbwis]p?", rest[-1]) else ("b" if rest else "c")
    values = [_int(v, "i2cset", "Data value", 0, 65535 if mode[0] == "w" else 255) for v in rest]
    if not _sure(io, "y" in o, "WARNING! This program can confuse your I2C bus, cause data loss and worse!\nI will write to device file /dev/i2c-1, chip address 0x%02x, data address\n0x%02x, %s.\n" % (
                 addr, reg, "no data" if not values else "data 0x%02x, mode %s" % (values[0], {"b": "byte", "w": "word", "i": "i2c block"}.get(mode[0], "byte")))):
        return 0
    try:
        if not values:
            bus.write_byte(addr, reg)
        elif mode[0] == "w":
            bus.write_word_data(addr, reg, values[0])
        elif mode[0] in "is":
            bus.write_i2c_block_data(addr, reg, values)
        else:
            bus.write_byte_data(addr, reg, values[0])
        if "r" in o and values and mode[0] in "bw":
            back = bus.read_word_data(addr, reg) if mode[0] == "w" else bus.read_byte_data(addr, reg)
            io.err("Value 0x%02x written, readback matched\n" % values[0] if back == values[0] else "Warning - data mismatch - wrote 0x%02x, read back 0x%02x\n" % (values[0], back))
    except OSError:
        raise Failed("Error: Write failed", 1)
    finally:
        bus.close()
    if False:
        yield ""
    return 0
def t_i2cdump(sh, argv, io):
    o, names = options("i2cdump", argv[1:], "yfaV", "r", {})
    if len(names) < 2:
        raise Failed("Error: No address specified!\nUsage: i2cdump [-f] [-y] [-r first-last] [-a] I2CBUS ADDRESS [MODE [BANK [BANKREG]]]\n  I2CBUS is an integer or an I2C bus name\n  ADDRESS is an integer (0x08 - 0x77, or 0x00 - 0x7f if -a is given)", 1)
    bus = _bus(names[0], "i2cdump")
    addr = _int(names[1], "i2cdump", "Chip address", 0 if "a" in o else 8, 127 if "a" in o else 0x77)
    first, last = 0, 255
    if "r" in o:
        m = re.fullmatch(r"(\w+)-(\w+)", o["r"])
        if not m:
            raise Failed("Error: Invalid range parameter!", 1)
        first, last = _int(m.group(1), "i2cdump", "Range"), _int(m.group(2), "i2cdump", "Range")
    if len(names) < 3:
        io.err("No size specified (using byte-data access)\n")
    if not _sure(io, "y" in o, "WARNING! This program can confuse your I2C bus, cause data loss and worse!\nI will probe file /dev/i2c-1, address 0x%x, mode byte\n" % addr):
        return 0
    out = "     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f    0123456789abcdef\n"
    try:
        for row in range(first & 0xf0, last + 1, 16):
            cells, text = "", ""
            for r in range(row, row + 16):
                if not first <= r <= last:
                    cells, text = cells + "   ", text + " "
                    continue
                try:
                    v = bus.read_byte_data(addr, r)
                    cells += "%02x " % v
                    text += chr(v) if 32 < v < 127 else "." if v in (0, 255) else "?"
                except OSError:
                    cells, text = cells + "XX ", text + "X"
            out += "%02x: %s   %s\n" % (row, cells, text)
    finally:
        bus.close()
    yield out
    return 0
# ---- The board's own
def _told(path):
    try:
        return open(path).read()
    except OSError:
        return ""
def t_vcgencmd(sh, argv, io):
    args = argv[1:]
    five = _core.board() == "PI5"
    if not args or args[0] in ("-h", "--help"):
        yield "vcgencmd [-t] command\nUse a command name as the first parameter\nTo see a list of commands, use 'vcgencmd commands'\n"
        return 0
    what, rest = args[0], args[1:]
    if what == "commands":
        yield 'commands="commands, measure_temp, measure_volts, measure_clock, get_throttled, get_mem, get_config, version, get_camera, bootloader_version, otp_dump, display_power"\n'
    elif what == "measure_temp":
        try:
            yield "temp=%.1f'C\n" % (int(_told("/sys/class/thermal/thermal_zone0/temp")) / 1000.0)
        except ValueError:
            yield "temp=45.0'C\n"
    elif what == "get_throttled":
        yield "throttled=0x0\n"
    elif what == "measure_volts":
        which = rest[0] if rest else "core"
        known = {"core": "0.8600" if not five else "0.7200", "sdram_c": "1.1000", "sdram_i": "1.1000", "sdram_p": "1.1000"}
        yield ("volt=%sV\n" % known[which]) if which in known else "bad arguments\n"
    elif what == "measure_clock":
        which = rest[0] if rest else "arm"
        try:
            hz = int(_told("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")) * 1000
        except ValueError:
            hz = 1500000000
        ids = {"arm": 48 if not five else 0, "core": 4, "uart": 22, "emmc": 50, "pwm": 30, "hdmi": 9, "v3d": 46}
        values = {"arm": hz + 398464 % 1000, "core": 500000992, "uart": 48001464, "emmc": 250000496, "pwm": 107143064, "hdmi": 0, "v3d": 500000992}
        yield ("frequency(%d)=%d\n" % (ids[which], values[which])) if which in ids else "frequency(0)=0\n"
    elif what == "get_mem":
        which = rest[0] if rest else ""
        yield {"arm": "arm=%s\n" % ("1020M" if five else "948M" if _core.board() != "PIZERO" else "448M"), "gpu": "gpu=%s\n" % ("4M" if five else "76M" if _core.board() != "PIZERO" else "64M")}.get(which, "")
    elif what == "version":
        yield "Sep 16 2025 13:02:05 \nCopyright (c) 2012 Broadcom\nversion 6c1d2a0f (release) (embedded)\n" if not five else "2025/09/16 13:02:05 \nCopyright (c) 2012 Broadcom\nversion 6c1d2a0f (release) (embedded)\n"
    elif what == "bootloader_version":
        yield "2025/05/08 15:13:17\nversion 4f6d9a2c (release)\ntimestamp 1746713597\nupdate-time 1746713597\ncapabilities 0x0000007f\n"
    elif what == "get_camera":
        try:
            from picamera2 import Picamera2
            n = len(Picamera2.global_camera_info())
        except Exception:
            n = 0
        yield "supported=0 detected=0, libcamera interfaces=%d\n" % n
    elif what == "get_config":
        text = _told("/boot/firmware/config.txt")
        which = rest[0] if rest else ""
        found = re.findall(r"(?m)^\s*(\w+)=(\w+)\s*$", text)
        if which in ("int", "str"):
            yield "".join(["%s=%s\n" % kv for kv in found if kv[1].isdigit() == (which == "int")])
        else:
            own = {"total_mem": "512" if _core.board() == "PIZERO" else "4096", "arm_freq": {"PI5": "2400", "PIZERO": "1000"}.get(_core.board(), "1800")}
            hit = [kv for kv in found if kv[0] == which] or [(which, own[which])] * (which in own)
            yield ("%s=%s\n" % hit[-1]) if hit else "%s is unknown\n" % which
    elif what == "display_power":
        yield "display_power=%s\n" % (rest[0] if rest and rest[0] in ("0", "1") else "1")
    elif what == "otp_dump":
        rev = re.search(r"Revision\s*:\s*(\w+)", _told("/proc/cpuinfo"))
        ser = re.search(r"Serial\s*:\s*(\w+)", _told("/proc/cpuinfo"))
        yield "28:%s\n30:00%s\n" % ((ser.group(1) if ser else "0")[-8:], (rev.group(1) if rev else "c03114").rjust(6, "0"))
    else:
        yield "error=1 error_msg=\"Command not registered\"\n"
    return 0
)py" R"py(def _config(key, value=None):  # reads, or changes, a line of /boot/firmware/config.txt
    path = "/boot/firmware/config.txt"
    text = _told(path)
    if value is None:
        m = re.findall(r"(?m)^\s*%s=(\S+)\s*$" % re.escape(key), text)
        return m[-1] if m else None
    rows, done = [], False
    for line in text.splitlines():
        if re.match(r"\s*#?\s*%s=" % re.escape(key), line):
            if not done:
                rows.append("%s=%s" % (key, value))
            done = True
        else:
            rows.append(line)
    if not done:
        rows.append("%s=%s" % (key, value))
    f = open(path, "w")
    f.write("\n".join(rows) + "\n")
    f.close()
def t_raspi_config(sh, argv, io):
    args = argv[1:]
    if not args or args[0] != "nonint":
        if not sh.root:
            raise Failed("Script must be run as root. Try 'sudo raspi-config'", 1)
        raise Failed("raspi-config: (its menu covers the whole screen, which the lab's terminal cannot show. Its settings can be given directly, for example:  sudo raspi-config nonint do_i2c 0   -  0 switches on, 1 off."
                     " In the lab the buses are there whatever is set)", 1)
    if len(args) < 2:
        return 0
    what, rest = args[1], args[2:]
    gets = {"get_i2c": ("dtparam=i2c_arm", "on"), "get_spi": ("dtparam=spi", "on"), "get_serial_hw": ("enable_uart", "1"), "get_camera": ("camera_auto_detect", "1")}
    model = _told("/proc/device-tree/model")
    if what in gets:
        key, on = gets[what]
        yield "0\n" if _config(key) == on else "1\n"
    elif what in ("do_i2c", "do_spi", "do_serial_hw", "do_camera", "do_serial_cons", "do_ssh", "do_vnc", "do_onewire", "do_rgpio", "do_hostname", "do_boot_behaviour", "do_expand_rootfs", "do_wifi_country",
                  "do_change_locale", "do_change_timezone", "do_configure_keyboard", "do_overscan", "do_memory_split", "do_boot_wait", "do_legacy", "do_fan", "do_audio", "do_blanking"):
        if not sh.root:
            raise Failed("Script must be run as root. Try 'sudo raspi-config'", 1)
        keys = {"do_i2c": "dtparam=i2c_arm", "do_spi": "dtparam=spi", "do_serial_hw": "enable_uart", "do_camera": "camera_auto_detect"}
        if what in keys:
            if not rest or rest[0] not in ("0", "1"):
                raise Failed("Usage: raspi-config nonint %s <0|1>  (0 switches it on, 1 off)" % what, 1)
            on = rest[0] == "0"
            _config(keys[what], ("on" if on else "off") if what in ("do_i2c", "do_spi") else "1" if on else "0")
        elif what == "do_hostname" and rest:
            f = open("/etc/hostname", "w")
            f.write(rest[0] + "\n")
            f.close()
        elif what == "do_ssh":
            _linux.note("off:ssh.service", "" if rest[:1] == ["0"] else "1")
        elif what == "do_change_timezone" and rest:
            f = open("/etc/timezone", "w")
            f.write(rest[0] + "\n")
            f.close()
    elif what == "get_hostname":
        yield (_told("/etc/hostname").strip() or "raspberrypi") + "\n"
    elif what == "get_ssh":
        yield "1\n"
    elif what in ("get_can_expand", "get_boot_cli", "get_vnc", "get_onewire", "get_rgpio", "get_boot_wait", "get_overscan", "get_blanking", "get_serial_cons", "get_fan", "get_pci", "get_leds",
                  "get_autologin"):  # (0 is yes: the lab's Raspberry Pi starts at its prompt, with pi logged in)
        yield {"get_boot_cli": "0", "get_autologin": "0", "get_overscan": "0", "get_leds": "-1"}.get(what, "1") + "\n"
    elif what == "get_pi_type":
        yield {"PI5": "5", "PIZERO": "3"}.get(_core.board(), "4") + "\n"
    elif what in ("is_pi", "is_pione", "is_pitwo", "is_pithree", "is_pifour", "is_pifive", "is_pizero", "is_cmfour", "is_cmfive", "is_pi500", "is_pihundred", "is_64bit", "is_wayland", "is_labwc",
                  "is_installed"):  # (it goes by the processor: a Zero 2 W has that of a Raspberry Pi 3, and is_pizero means the first Zero)
        return 0 if what in ("is_pi", "is_64bit") or what == {"PI5": "is_pifive", "PIZERO": "is_pithree"}.get(_core.board(), "is_pifour") else 1
    elif what == "get_config_var" and rest:
        yield (_config(rest[0]) or "0") + "\n"
    elif what == "get_wifi_country":
        yield "GB\n"
    else:
        raise Failed("raspi-config: (nonint %s is not among the settings that the lab's Raspberry Pi knows)" % what, 1)
    return 0
def t_dtoverlay(sh, argv, io):
    args = argv[1:]
    if argv[0] == "dtparam":
        if not args or args[0] in ("-l", "--list"):
            yield "No overlays loaded\n" if args else "No parameters specified\n"
            return 0 if args else 1
        if args[0] == "-h":
            yield "Usage:\n  dtparam                Display help on all parameters\n  dtparam <param>=<val>...\n                         Add an overlay (with parameters)\n  dtparam -l             List active overlays/dtparams\n"
            return 0
        if not sh.root:
            raise Failed("* Must be run as root - try 'sudo dtparam ...'", 1)
        return 0
    if not args or args[0] in ("-l", "--list"):
        held = _linux.note("overlays") or ""
        yield ("Overlays (in load order):\n" + "".join(["%d:  %s\n" % (k, x) for k, x in enumerate(held.split("\n"))])) if held else "No overlays loaded\n"
        return 0
    if args[0] in ("-a", "--all"):
        yield "All overlays (* = loaded):\n  gpio-ir\n  gpio-ir-tx\n  i2c-rtc\n  pwm\n  pwm-2chan\n  spi1-1cs\n  uart2\n  w1-gpio\n"
        return 0
    if args[0] in ("-h", "--help"):
        yield "Usage:\n  dtoverlay <overlay> [<param>=<val>...]\n                         Add an overlay (with parameters)\n  dtoverlay -l           List active overlays/dtparams\n  dtoverlay -a           List all overlays (marking the active)\n"
        return 0
    if not sh.root:
        raise Failed("* Must be run as root - try 'sudo dtoverlay ...'", 1)
    if args[0] in ("-r", "-R"):
        _linux.note("overlays", "")
        return 0
    _linux.note("overlays", ((_linux.note("overlays") or "") + "\n" + " ".join(args)).strip("\n"))
    return 0
def t_ir(sh, argv, io):
    import _ircore
    out, wrong, code = _ircore.command(argv[0], argv[1:])
    if wrong:
        io.err(wrong)
    if out:
        yield out
    return code
def t_camera(sh, argv, io):
    name = argv[0]
    o, names = options(name, argv[1:], "nvr", "otqWHCRE", {"--output": "o", "--timeout": "t", "--width": "W", "--height": "H", "--nopreview": "n", "--list-cameras": "L", "--quality": "q", "--immediate": "I",
                                                    "--verbose": "v", "--camera": "C", "--rotation": "R", "--hflip": "F", "--vflip": "V", "--encoding": "E", "--raw": "r", "--version": "Z"})
    if name in ("raspistill", "raspivid"):
        raise Failed("%s: command not found  (since Raspberry Pi OS Bullseye the camera's tools are rpicam-still and rpicam-vid)" % name, 127)
    try:
        from picamera2 import Picamera2
        found = Picamera2.global_camera_info()
    except Exception:
        found = []
    if "L" in o:
        if not found:
            yield "No cameras available!\n"
            return 0
        modes = {"imx708": "4608x2592 [14.35 fps - (0, 0)/4608x2592 crop]", "imx219": "3280x2464 [21.19 fps - (0, 0)/3280x2464 crop]", "ov5647": "2592x1944 [15.63 fps - (0, 0)/2592x1944 crop]"}
        yield "Available cameras\n-----------------\n" + "".join(["%d : %s [%s] (%s)\n    Modes: 'SRGGB10_CSI2P' : %s\n" % (c["Num"], c["Model"], modes.get(c["Model"], "640x480").split(" ")[0], c["Id"], modes.get(c["Model"], "640x480 [30.00 fps]"))
                                                                for c in found])
        return 0
    if not found:
        raise Failed("ERROR: *** no cameras available ***", 255)
    if name.endswith("-vid") or name.endswith("-raw"):
        raise Failed("%s: (the lab's camera gives single pictures: rpicam-still -o picture.jpg, or Picamera2 in a program)" % name, 1)
    wait = 5.0
    if "t" in o:
        m = re.fullmatch(r"(\d+\.?\d*)(ms|s|sec|min|)", o["t"])
        if not m:
            raise Failed("ERROR: *** bad timeout '%s' ***" % o["t"], 255)
        wait = float(m.group(1)) * {"ms": 0.001, "": 0.001, "s": 1.0, "sec": 1.0, "min": 60.0}[m.group(2)]
    cam = Picamera2(int(o["C"]) if isinstance(o.get("C"), str) and o["C"].isdigit() else 0)
    try:
        cam.start()
        time.sleep(0.0 if "I" in o else wait)
        if "o" in o and not name.endswith("-hello"):
            path = sh.path(o["o"])
            try:
                cam.capture_file(path)
            except OSError as e:
                raise Failed("ERROR: *** failed to open output file %s: %s ***" % (o["o"], why(e)), 255)
            io.err("Still capture image received\n")
    finally:
        cam.stop()
        cam.close()
    if False:
        yield ""
    return 0
_BOARDS = {"PI5": ("5B", "c04170", "BCM2712", "4GB", "4 (of which 2 USB3)", "1 (1000Mbps max. speed)", 2, 2),
           "PIZERO": ("Zero2W", "902120", "BCM2837", "512MB", "1 (of which 0 USB3)", "0 (0Mbps max. speed)", 1, 0)}
)py" R"py(def t_pinout(sh, argv, io):  # gpiozero's own: which board this is, and what is on its forty pins
    b = _BOARDS.get(_core.board(), ("4B", "c03114", "BCM2711", "4GB", "4 (of which 2 USB3)", "1 (1000Mbps max. speed)", 1, 1))
    out = ("Description        : Raspberry Pi %s rev 1.%s\nRevision           : %s\nSoC                : %s\nRAM                : %s\nStorage            : MicroSD\n"
           "USB ports          : %s\nEthernet ports     : %s\nWi-fi              : True\nBluetooth          : True\nCamera ports (CSI) : %d\nDisplay ports (DSI): %d\n\n"
           % (b[0], "4" if b[0] == "4B" else "0", b[1], b[2], b[3], b[4], b[5], b[6], b[7]))
    out += "(the lab leaves out the drawing of the board that a real Raspberry Pi shows here)\n\nJ8:\n"
    def label(p):
        return {"3v3": "3V3", "5v": "5V", "gnd": "GND"}.get(HEADER[p], "GPIO%s" % HEADER[p])
    for p in range(1, 41, 2):
        out += "%6s %4s %-4s %-6s\n" % (label(p), "(%d)" % p, "(%d)" % (p + 1), label(p + 1))
    yield out + "\nFor further information, please refer to https://pinout.xyz/\n"
    return 0
TABLE = {"pinout": _tool(t_pinout), "pinctrl": _tool(t_pinctrl), "raspi-gpio": _tool(t_raspi_gpio), "gpiodetect": _tool(t_gpiodetect), "gpioinfo": _tool(t_gpioinfo), "gpioget": _tool(t_gpioget), "gpioset": _tool(t_gpioset),
         "gpiomon": _tool(t_gpiomon), "i2cdetect": _tool(t_i2cdetect), "i2cget": _tool(t_i2cget), "i2cset": _tool(t_i2cset), "i2cdump": _tool(t_i2cdump), "vcgencmd": _tool(t_vcgencmd),
         "raspi-config": _tool(t_raspi_config), "dtoverlay": _tool(t_dtoverlay), "dtparam": _tool(t_dtoverlay), "ir-keytable": _tool(t_ir), "ir-ctl": _tool(t_ir), "rpicam-still": _tool(t_camera),
         "rpicam-jpeg": _tool(t_camera), "rpicam-hello": _tool(t_camera), "rpicam-vid": _tool(t_camera), "rpicam-raw": _tool(t_camera), "libcamera-still": _tool(t_camera), "libcamera-jpeg": _tool(t_camera),
         "libcamera-hello": _tool(t_camera), "libcamera-vid": _tool(t_camera), "raspistill": _tool(t_camera), "raspivid": _tool(t_camera)}
)py", nullptr},
    {"_tooln", kPi, R"py(
import os, re, time, _core, _linux, _net
import _bashx
from _bashx import Failed, options, whole, why, quote, IO, Text, Terminal
# Commands for the network: the lab's own, in which the boards of a circuit and its router are.
def _tool(fn):
    def run(sh, argv, io):
        try:
            status = yield from fn(sh, argv, io)
        except Failed as e:
            io.err(e.text + "\n")
            status = e.status
        return status or 0
    return run
def _told(path):
    try:
        return open(path).read().strip()
    except OSError:
        return ""
def where():  # ((address, mask, gateway, DNS) or None, (name, MAC, channel) or None, its own MAC as text)
    at = _net.about() if _net.link() == 4 else None
    return at, (_net.net() if at else None), ":".join(["%02x" % b for b in _net.mac()])
def bits(mask):
    return sum([bin(int(x)).count("1") for x in mask.split(".")])
def wide(at):  # the address that all of its network hear
    return ".".join([str(int(x) | 255 - int(y)) for x, y in zip(at[0].split("."), at[1].split("."))])
def base(at):
    return ".".join([str(int(x) & int(y)) for x, y in zip(at[0].split("."), at[1].split("."))])
def cards():  # the names of its network cards, in the order of their numbers
    return ["lo"] + (["eth0"] if _core.board() != "PIZERO" else []) + ["wlan0"]
def t_ping(sh, argv, io):
    import socket
    o, names = options("ping", argv[1:], "46qnvDbfA", "cWwistI", {})
    if not names:
        raise Failed("ping: usage error: Destination address required", 2)
    host = names[0]
    try:
        most = whole("ping", o["c"]) if "c" in o else None
        limit, every, deadline = float(o.get("W", "1")), float(o.get("i", "1")), float(o["w"]) if "w" in o else None
    except ValueError:
        raise Failed("ping: invalid argument", 2)
    try:
        to = socket.gethostbyname(host)
    except OSError as e:
        raise Failed("ping: %s: %s" % (host, e.args[-1] if e.args else "Name or service not known"), 2)
    if _net.link() != 4 and not to.startswith("127."):
        raise Failed("ping: connect: Network is unreachable", 2)
    yield "PING %s (%s) 56(84) bytes of data.\n" % (host, to)
    times, sent, begun, last, lost = [], 0, time.time(), 0.0, 0
    who = to if host == to or "n" in o else "%s (%s)" % (host, to)
    at = _net.about() if _net.link() == 4 else None
    near = at is not None and not to.startswith("127.") and base((to, at[1])) == base(at) and "W" not in o  # (a neighbour: the computer itself finds out that nobody has this address)
    try:
        while (most is None or sent < most) and (deadline is None or time.time() - begun < deadline):
            if sent:
                time.sleep(max(0.0, begun + sent * every - time.time()))
            sent += 1
            last = time.time() - begun
            t = 0.00004 if to.startswith("127.") or (_net.link() == 4 and to == _net.about()[0]) else _net.ping(to, limit)
            if t is not None:
                t *= 1000
                times.append(t)
                last += t / 1000 if most is not None and sent == most else 0.0
                if "q" not in o:
                    yield "64 bytes from %s: icmp_seq=%d ttl=64 time=%s ms\n" % (who, sent, "%.3f" % t if t < 1 else "%.2f" % t if t < 10 else "%.1f" % t if t < 100 else "%.0f" % t)
            elif near:
                lost += 1
                if "q" not in o:
                    yield "From %s icmp_seq=%d Destination Host Unreachable\n" % (at[0], sent)
    except KeyboardInterrupt:
        pass
    out = "\n--- %s ping statistics ---\n%d packets transmitted, %d received, %s%d%% packet loss, time %dms\n" % (host, sent, len(times), "+%d errors, " % lost if lost else "",
                                                                                                   100 * (sent - len(times)) // max(1, sent), 1000 * last)
    if times:
        mean = sum(times) / len(times)
        out += "rtt min/avg/max/mdev = %.3f/%.3f/%.3f/%.3f ms\n" % (min(times), mean, max(times), max(0.0, sum([t * t for t in times]) / len(times) - mean * mean) ** 0.5)
    elif lost > 1:
        out += "pipe %d\n" % min(lost, 3)
    yield out
    return 0 if times else 1
def t_ip(sh, argv, io):
    args = [a for a in argv[1:] if not a.startswith("-")]
    flags = [a for a in argv[1:] if a.startswith("-")]
    brief = "-br" in flags or "-brief" in flags
    what = args[0] if args else ""
    at, net, mac = where()
    ether = _told("/sys/class/net/eth0/address") or "d8:3a:dd:00:00:01"
    only = args[-1] if len(args) > 2 and args[-2] in ("show", "dev") else args[2] if len(args) > 2 and args[1] == "show" else None
    if what in ("l", "li", "lin", "link") and args[1:2] == ["set"]:  # ip link set wlan0 up, or down: its radio
        rest = [a for a in args[2:] if a != "dev"]
        if not rest or rest[0] not in cards():
            raise Failed("Cannot find device \"%s\"" % (rest[0] if rest else ""), 1)
        if not sh.root:
            raise Failed("RTNETLINK answers: Operation not permitted", 2)
        if rest[0] == "wlan0" and rest[1:2] in (["up"], ["down"]):
            _net.radio(rest[1] == "up")
        return 0
    if what in ("a", "ad", "add", "addr", "address", "l", "li", "lin", "link"):
        link = what.startswith("l")
        if only is not None and only not in cards():
            raise Failed("Device \"%s\" does not exist." % only, 1)
        out = ""
        for k, c in enumerate(cards()):
            if only is not None and c != only:
                continue
            up = c == "lo" or (c == "wlan0" and at)
            if brief:
                addr = "127.0.0.1/8 " + ("" if "-4" in flags else "::1/128 ") if c == "lo" else "%s/%d " % (at[0], bits(at[1])) if c == "wlan0" and at else ""
                if not link and not addr and ("-4" in flags or "-6" in flags):
                    continue
                out += ("%-16s %-14s %s\n" % (c, "UNKNOWN" if c == "lo" else "UP" if up else "DOWN", ("00:00:00:00:00:00" if c == "lo" else ether if c == "eth0" else mac) + (" <LOOPBACK,UP,LOWER_UP>" if c == "lo" else " <BROADCAST,MULTICAST,UP,LOWER_UP>" if up else " <NO-CARRIER,BROADCAST,MULTICAST,UP>")) if link
                        else "%-16s %-14s %s\n" % (c, "UNKNOWN" if c == "lo" else "UP" if up else "DOWN", addr))
                continue
            if c == "lo":
                out += "%d: lo: <LOOPBACK,UP,LOWER_UP> mtu 65536 qdisc noqueue state UNKNOWN %sgroup default qlen 1000\n    link/loopback 00:00:00:00:00:00 brd 00:00:00:00:00:00\n" % (k + 1, "mode DEFAULT " if link else "")
                if not link:
                    out += "    inet 127.0.0.1/8 scope host lo\n       valid_lft forever preferred_lft forever\n" + ("" if "-4" in flags else "    inet6 ::1/128 scope host noprefixroute \n       valid_lft forever preferred_lft forever\n")
            else:
                out += "%d: %s: <%s> mtu 1500 qdisc %s state %s %sgroup default qlen 1000\n    link/ether %s brd ff:ff:ff:ff:ff:ff\n" % (
                    k + 1, c, "BROADCAST,MULTICAST,UP,LOWER_UP" if up else "NO-CARRIER,BROADCAST,MULTICAST,UP", "mq" if c == "eth0" else "pfifo_fast", "UP" if up else "DOWN", "mode DEFAULT " if link else "", ether if c == "eth0" else mac)
                if up and not link:
                    out += "    inet %s/%d brd %s scope global dynamic noprefixroute wlan0\n       valid_lft 86337sec preferred_lft 86337sec\n" % (at[0], bits(at[1]), wide(at))
        yield out
        return 0
    if what in ("r", "ro", "rou", "route"):
        if at:
            yield "default via %s dev wlan0 proto dhcp src %s metric 600 \n%s/%d dev wlan0 proto kernel scope link src %s metric 600 \n" % (at[2], at[0], base(at), bits(at[1]), at[0])
        return 0
    if what in ("n", "neigh", "neighbour"):
        if at:
            yield "%s dev wlan0 lladdr %s REACHABLE \n" % (at[2], ":".join(["%02x" % b for b in net[1]]))
        return 0
    if what == "":
        raise Failed("Usage: ip [ OPTIONS ] OBJECT { COMMAND | help }\nwhere  OBJECT := { address | link | neighbour | route }\n       OPTIONS := { -4 | -br[ief] }", 255)
    raise Failed("Object \"%s\" is unknown, try \"ip help\"." % what, 1)
def t_ifconfig(sh, argv, io):
    at, net, mac = where()
    names = [a for a in argv[1:] if not a.startswith("-")]
    if names and names[0] not in cards():
        raise Failed("%s: error fetching interface information: Device not found" % names[0], 1)
    if names[1:2] in (["up"], ["down"]):  # its radio, for wlan0
        if not sh.root:
            raise Failed("SIOCSIFFLAGS: Operation not permitted", 255)
        if names[0] == "wlan0":
            _net.radio(names[1] == "up")
        return 0
    out = ""
    for c in cards():
        if names and c != names[0]:
            continue
        if c == "lo":
            out += "lo: flags=73<UP,LOOPBACK,RUNNING>  mtu 65536\n        inet 127.0.0.1  netmask 255.0.0.0\n        inet6 ::1  prefixlen 128  scopeid 0x10<host>\n        loop  txqueuelen 1000  (Local Loopback)\n\n"
        else:
            up = c == "wlan0" and at
            out += "%s: flags=%s  mtu 1500\n%s        ether %s  txqueuelen 1000  (Ethernet)\n\n" % (c, "4163<UP,BROADCAST,RUNNING,MULTICAST>" if up else "4099<UP,BROADCAST,MULTICAST>",
                   "        inet %s  netmask %s  broadcast %s\n" % (at[0], at[1], wide(at)) if up else "", mac if c == "wlan0" else (_told("/sys/class/net/eth0/address") or "d8:3a:dd:00:00:01"))
    yield out
    return 0
)py" R"py(def t_iwconfig(sh, argv, io):
    at, net, mac = where()
    out = ""
    names = [a for a in argv[1:] if not a.startswith("-")]
    if names and names[0] not in cards():
        raise Failed("%-9s No such device\n" % names[0], 237)
    for c in cards():
        if names and c != names[0]:
            continue
        if c != "wlan0":
            io.err("%-9s no wireless extensions.\n\n" % c)
        elif not net:
            out += "wlan0     IEEE 802.11  ESSID:off/any  \n          Mode:Managed  Access Point: Not-Associated   \n          Retry short limit:7   RTS thr:off   Fragment thr:off\n          Power Management:on\n          \n"
        else:
            dbm = _net.strength()
            out += ('wlan0     IEEE 802.11  ESSID:"%s"  \n          Mode:Managed  Frequency:%.3f GHz  Access Point: %s   \n          Bit Rate=72.2 Mb/s   Tx-Power=31 dBm   \n          Retry short limit:7   RTS thr:off   Fragment thr:off\n'
                    '          Power Management:on\n          Link Quality=%d/70  Signal level=%d dBm  \n          \n') % (net[0], 2.407 + 0.005 * net[2], ":".join(["%02X" % b for b in net[1]]), max(0, min(70, dbm + 110)), dbm)
    yield out
    return 0
def t_iwgetid(sh, argv, io):
    at, net, mac = where()
    if not net:
        return 255
    yield net[0] + "\n" if "-r" in argv or "--raw" in argv else 'wlan0     ESSID:"%s"\n' % net[0]
    return 0
def t_iwlist(sh, argv, io):
    if "scan" not in " ".join(argv[1:]) and "scanning" not in argv:
        raise Failed("Usage: iwlist [interface] scanning [essid NNN] [last]", 1)
    if not _net.radio():
        raise Failed("wlan0     Interface doesn't support scanning : Network is down\n", 255)
    out = "wlan0     Scan completed :\n"
    for k, (name, mac, channel, dbm, free) in enumerate(_net.scan()):
        out += ("          Cell %02d - Address: %s\n                    Channel:%d\n                    Frequency:%.3f GHz (Channel %d)\n                    Quality=%d/70  Signal level=%d dBm  \n"
                "                    Encryption key:%s\n                    ESSID:\"%s\"\n") % (k + 1, ":".join(["%02X" % b for b in mac]), channel, 2.407 + 0.005 * channel, channel, max(0, min(70, dbm + 110)), dbm, "off" if free else "on", name)
        out += "" if free else "                    IE: IEEE 802.11i/WPA2 Version 1\n                        Group Cipher : CCMP\n                        Pairwise Ciphers (1) : CCMP\n                        Authentication Suites (1) : PSK\n"
    yield out
    return 0
def _bars(dbm):
    q = max(0, min(100, 2 * (dbm + 100)))
    return q, "\u2582\u2584\u2586\u2588" if q > 75 else "\u2582\u2584\u2586_" if q > 50 else "\u2582\u2584__" if q > 25 else "\u2582___"
def _table(rows, terse, picked):  # a table of nmcli: with -t its values stand between colons, without a head
    if picked:
        head = [h.upper() for h in rows[0]]
        cols = [head.index(p) for p in picked if p in head]
        if not cols:
            raise Failed("Error: invalid field '%s'; allowed fields: %s." % (picked[0], ",".join(head)), 2)
        rows = [[r[k] for k in cols] for r in rows]
    if terse:
        return "".join([":".join([("" if v == "--" else v).replace("\\", "\\\\").replace(":", "\\:") for v in r]) + "\n" for r in rows[1:]])
    w = [max([len(r[k]) for r in rows]) for k in range(len(rows[0]))]
    return "".join(["  ".join([r[k].ljust(w[k]) for k in range(len(r))]) + " \n" for r in rows])
def t_nmcli(sh, argv, io):
    args, rest, terse, picked = [], argv[1:], False, None
    while rest:
        a = rest.pop(0)
        if a in ("-t", "--terse"):
            terse = True
        elif a in ("-f", "--fields", "-g", "--get-values") and rest:
            picked, terse = rest.pop(0).upper().split(","), terse or a in ("-g", "--get-values")
        elif a in ("-m", "--mode", "-c", "--colors", "-e", "--escape", "-w", "--wait") and rest:
            rest.pop(0)
        elif not a.startswith("-"):
            args.append(a)
    at, net, mac = where()
    first = args[0] if args else "general"
    if first in ("d", "dev", "device") and len(args) > 1 and args[1] in ("w", "wifi"):
        verb = args[2] if len(args) > 2 else "list"
        if verb in ("list", "rescan"):
            rows = [("IN-USE", "BSSID", "SSID", "MODE", "CHAN", "RATE", "SIGNAL", "BARS", "SECURITY", "ACTIVE", "FREQ", "DEVICE")]
            for name, m, channel, dbm, free in _net.scan():
                q, b = _bars(dbm)
                mine = bool(net and name == net[0] and bytes(m) == bytes(net[1]))
                rows.append(("*" if mine else "", ":".join(["%02X" % x for x in m]), name or "--", "Infra", str(channel), "130 Mbit/s", str(q), b, "--" if free else "WPA2", "yes" if mine else "no",
                             "%d MHz" % (2407 + 5 * channel), "wlan0"))
            picked = picked or list(rows[0][:9])
            if verb == "rescan":
                return 0
            yield _table(rows, terse, picked)
            return 0
        if verb in ("connect", "c"):
            if len(args) < 4:
                raise Failed("Error: SSID or BSSID are missing.", 2)
            ssid, word = args[3], ""
            if "password" in args[4:]:
                word = args[args.index("password", 4) + 1] if args.index("password", 4) + 1 < len(args) else ""
            if ssid not in [r[0] for r in _net.scan()]:
                raise Failed("Error: No network with SSID '%s' found." % ssid, 10)
            _net.join(ssid, word, True)
            end = time.time() + 12.0
            while time.time() < end and _net.link() != 4:
                time.sleep(0.2)
            if _net.link() != 4:
                raise Failed("Error: Connection activation failed: Secrets were required, but not provided.", 4)
            import hashlib
            h = hashlib.md5(ssid.encode()).hexdigest()
            yield "Device 'wlan0' successfully activated with '%s-%s-%s-%s-%s'.\n" % (h[:8], h[8:12], h[12:16], h[16:20], h[20:32])
            return 0
        raise Failed("Error: argument '%s' not understood. Try passing --help instead." % verb, 2)
    if first in ("d", "dev", "device"):
        verb = args[1] if len(args) > 1 else "status"
        if verb in ("disconnect", "down") and len(args) > 2:
            if args[2] == "wlan0":
                _net.leave()
                yield "Device 'wlan0' successfully disconnected.\n"
                return 0
            raise Failed("Error: Device '%s' not found." % args[2], 10)
        rows = [("DEVICE", "TYPE", "STATE", "CONNECTION"), ("wlan0", "wifi", "connected" if net else "disconnected", net[0] if net else "--"), ("lo", "loopback", "connected (externally)", "lo")]
        rows += [("eth0", "ethernet", "unavailable", "--")] if "eth0" in cards() else []
        yield _table(rows, terse, picked)
        return 0
    if first in ("c", "con", "connection"):
        import hashlib
        rows = [("NAME", "UUID", "TYPE", "DEVICE")]
        for n, kind, dev in ([(net[0], "wifi", "wlan0")] if net else []) + [("lo", "loopback", "lo")] + ([("Wired connection 1", "ethernet", "--")] if "eth0" in cards() else []):
            h = hashlib.md5(n.encode()).hexdigest()
            rows.append((n, "%s-%s-%s-%s-%s" % (h[:8], h[8:12], h[12:16], h[16:20], h[20:32]), kind, dev))
        yield _table(rows, terse, picked)
        return 0
    if first in ("r", "radio"):
        if len(args) > 2 and args[2] in ("on", "off"):
            _net.radio(args[2] == "on")
            return 0
        on = _net.radio()
        yield ("enabled\n" if on else "disabled\n") if len(args) > 1 else "WIFI-HW  WIFI      WWAN-HW  WWAN    \nenabled  %s  missing  enabled \n" % ("enabled " if on else "disabled")
        return 0
    if first in ("g", "general"):
        if len(args) > 1 and args[1] == "hostname":
            yield (_told("/etc/hostname") or "raspberrypi") + "\n"
            return 0
        yield "STATE      CONNECTIVITY  WIFI-HW  WIFI     WWAN-HW  WWAN    METERED \n%s  %s  enabled  enabled  missing  enabled  no (guessed) \n" % ("connected " if net else "disconnected", "full        " if net else "none        ")
        return 0
    raise Failed("Error: argument '%s' not understood. Try passing --help instead." % first, 2)
def t_host(sh, argv, io):
    import socket
    names = [a for a in argv[1:] if not a.startswith("-")]
    if not names:
        raise Failed("Usage: %s name" % argv[0], 1)
    at = _net.about() if _net.link() == 4 else None
    try:
        ip = socket.gethostbyname(names[0])
    except OSError:
        if argv[0] == "nslookup":
            yield "Server:\t\t%s\nAddress:\t%s#53\n\n** server can't find %s: NXDOMAIN\n\n" % (at[3] if at else "127.0.0.1", at[3] if at else "127.0.0.1", names[0])
            return 1
        raise Failed("Host %s not found: 3(NXDOMAIN)" % names[0], 1) if argv[0] == "host" else Failed("", 2)
    if argv[0] == "nslookup":
        yield "Server:\t\t%s\nAddress:\t%s#53\n\nNon-authoritative answer:\nName:\t%s\nAddress: %s\n\n" % (at[3] if at else "127.0.0.1", at[3] if at else "127.0.0.1", names[0], ip)
    elif argv[0] == "getent":
        yield "%-15s %s\n" % (ip, names[-1])
    else:
        yield "%s has address %s\n" % (names[0], ip)
    return 0
)py" R"py(def t_getent(sh, argv, io):
    args = argv[1:]
    if len(args) >= 2 and args[0] in ("hosts", "ahosts", "ahostsv4"):
        status = yield from t_host(sh, ["getent", args[1]], io)
        return status
    if args[:1] in (["passwd"], ["group"]):
        rows = [l for l in open("/etc/" + args[0]).read().splitlines() if len(args) < 2 or l.split(":")[0] == args[1] or l.split(":")[2] == args[1]]
        yield "".join([l + "\n" for l in rows])
        return 0 if rows else 2
    raise Failed("Unknown database: %s\nTry `getent --help' or `getent --usage' for more information." % (args[0] if args else ""), 1)
def t_arp(sh, argv, io):  # whom it has talked to lately: the router
    at, net, mac = where()
    if at:
        hard = ":".join(["%02x" % b for b in net[1]])
        yield "? (%s) at %s [ether] on wlan0\n" % (at[2], hard) if "-a" in argv[1:] else "Address                  HWtype  HWaddress           Flags Mask            Iface\n%-24s ether   %-19s C                     wlan0\n" % (at[2], hard)
    return 0
def t_rfkill(sh, argv, io):  # the switches of its radios
    args = [a for a in argv[1:] if not a.startswith("-")]
    state = "unblocked" if _net.radio() else "blocked"
    if not args:
        yield "ID TYPE      DEVICE      SOFT      HARD\n 0 bluetooth hci0   unblocked unblocked\n 1 wlan      phy0   %9s unblocked\n" % state
    elif args[0] == "list":
        yield "0: hci0: Bluetooth\n\tSoft blocked: no\n\tHard blocked: no\n1: phy0: Wireless LAN\n\tSoft blocked: %s\n\tHard blocked: no\n" % ("no" if _net.radio() else "yes")
    elif args[0] in ("block", "unblock") and len(args) > 1:
        if args[1] not in ("wifi", "wlan", "all", "1", "bluetooth", "0"):
            raise Failed("rfkill: invalid identifier: %s" % args[1], 1)
        if args[1] in ("wifi", "wlan", "all", "1"):
            _net.radio(args[0] == "unblock")
    else:
        raise Failed("rfkill: unknown command: %s\nTry 'rfkill --help' for more information." % args[0], 1)
    return 0
def _doors(flags):  # what the programs of this computer have open in the network, as ss and netstat choose with -t -u -l -a
    tcp, udp = "t" in flags or "u" not in flags, "u" in flags or "t" not in flags
    rows = []
    for pid, prog, here, port, stream, listens, there, far in _linux.doors():
        waits = listens or not stream
        if (tcp if stream else udp) and ("a" in flags or waits == ("l" in flags)):
            rows.append(("tcp" if stream else "udp", here if not waits or here != "0.0.0.0" else "0.0.0.0", port, "0.0.0.0" if waits else there, far, waits, pid, prog.rsplit("/", 1)[-1]))
    return sorted(rows, key=lambda r: (r[0], not r[5], r[2]))
def _flags(argv):
    return "".join([a[1:] for a in argv[1:] if a.startswith("-") and not a.startswith("--")])
def t_ss(sh, argv, io):
    flags = _flags(argv)
    out = ("Netid " if "u" in flags or "t" not in flags else "") + "State  Recv-Q Send-Q Local Address:Port Peer Address:PortProcess\n"
    for kind, here, port, there, far, waits, pid, prog in _doors(flags):
        state = "LISTEN" if waits and kind == "tcp" else "UNCONN" if waits else "ESTAB "
        who = ' users:(("%s",pid=%d,fd=3))' % (prog, pid) if "p" in flags and sh.root else ""
        out += ("%-5s " % kind if out.startswith("Netid") else "") + "%s %-6d %-6d %13s:%-4s %12s:%-4s%s\n" % (state, 0, 128 if waits and kind == "tcp" else 0, here, port, there, far if not waits else "*", who or " ")
    yield out
    return 0
def t_netstat(sh, argv, io):
    flags = _flags(argv)
    if "r" in flags:
        at = _net.about() if _net.link() == 4 else None
        yield "Kernel IP routing table\nDestination     Gateway         Genmask         Flags   MSS Window  irtt Iface\n" + (
            "%-15s %-15s %-15s UG        0 0          0 wlan0\n%-15s %-15s %-15s U         0 0          0 wlan0\n" % ("default" if "n" not in flags else "0.0.0.0", at[2], "0.0.0.0", base(at), "0.0.0.0", at[1]) if at else "")
        return 0
    if "p" in flags and not sh.root:
        io.err("(Not all processes could be identified, non-owned process info\n will not be shown, you would have to be root to see it all.)\n")
    out = "Active Internet connections (%s)\nProto Recv-Q Send-Q Local Address           Foreign Address         State      %s\n" % (
        "servers and established" if "a" in flags else "only servers" if "l" in flags else "w/o servers", " PID/Program name    " if "p" in flags else "")
    for kind, here, port, there, far, waits, pid, prog in _doors(flags):
        out += "%-5s %6d %6d %-23s %-23s %-11s%s\n" % (kind, 0, 0, "%s:%d" % (here, port), "%s:%s" % (there, "*" if waits else far), "LISTEN" if waits and kind == "tcp" else "" if waits else "ESTABLISHED",
                                                       " %d/%s" % (pid, prog) if "p" in flags else "")
    yield out
    return 0
def t_nc(sh, argv, io):  # netcat: is somebody at that port? what comes from there? and the other way round with -l
    import socket
    o, names = options("nc", argv[1:], "zvlnukN46", "wpq", {})
    if "l" in o:
        port = o.get("p") or (names[-1] if names else "")
        if not port.isdigit():
            raise Failed("usage: nc [-46lNnuvz] [-p source_port] [-w timeout] [destination] [port]", 1)
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM if "u" in o else socket.SOCK_STREAM)
        try:
            s.bind(("0.0.0.0", int(port)))
        except OSError:
            s.close()
            raise Failed("nc: Address already in use", 1)
        try:
            if "v" in o:
                io.err("Listening on 0.0.0.0 %s\n" % port)
            if "u" in o:
                yield s.recvfrom(65536)[0].decode("utf-8", "replace")
                return 0
            s.listen(1)
            c, who = s.accept()
            try:
                if "v" in o:
                    io.err("Connection received on %s %d\n" % (who[0], who[1]))
                if not isinstance(io.inp, Terminal):  # (what it was given to say to whoever calls)
                    c.sendall(io.inp.read().encode())
                while True:
                    got = c.recv(4096)
                    if not got:
                        break
                    yield got.decode("utf-8", "replace")
            finally:
                c.close()
        finally:
            s.close()
        return 0
    if len(names) < 2 or not names[1].isdigit():
        raise Failed("usage: nc [-46lNnuvz] [-p source_port] [-w timeout] [destination] [port]", 1)
    host, port = names[0], int(names[1])
    try:
        to = socket.gethostbyname(host)
    except OSError:
        raise Failed("nc: getaddrinfo for host \"%s\" port %d: Name or service not known" % (host, port), 1)
    named = host if host == to else "%s (%s)" % (host, to)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM if "u" in o else socket.SOCK_STREAM)
    try:
        s.settimeout(float(o["w"]) if "w" in o else None)
        try:
            s.connect((to, port))
        except OSError as e:
            late = "timed out" in str(e)
            if "v" in o or not late:
                io.err("nc: connect to %s port %d (tcp) %s\n" % (named, port, "timed out: Operation now in progress" if late else "failed: Connection refused"))
            return 1
        if "v" in o:
            io.err("Connection to %s %d port [%s/*] succeeded!\n" % (named, port, "udp" if "u" in o else "tcp"))
        if "z" in o:
            return 0
        if not isinstance(io.inp, Terminal):  # (what it was given to send; from the keys it takes nothing here)
            s.sendall(io.inp.read().encode())
        if "u" in o:
            return 0
        s.shutdown(socket.SHUT_WR)
        try:
            while True:
                got = s.recv(4096)
                if not got:
                    break
                yield got.decode("utf-8", "replace")
        except OSError:
            pass
    finally:
        s.close()
    return 0
TABLE = {"arp": _tool(t_arp), "rfkill": _tool(t_rfkill), "ss": _tool(t_ss), "netstat": _tool(t_netstat), "nc": _tool(t_nc), "netcat": _tool(t_nc), "ping": _tool(t_ping), "ip": _tool(t_ip), "ifconfig": _tool(t_ifconfig), "iwconfig": _tool(t_iwconfig), "iwgetid": _tool(t_iwgetid), "iwlist": _tool(t_iwlist), "nmcli": _tool(t_nmcli),
         "host": _tool(t_host), "nslookup": _tool(t_host), "getent": _tool(t_getent)}
)py", nullptr},
    {"_toolw", kPi, R"py(
import os, re, time, _core, _linux
import _bashx
from _bashx import Failed, options, whole, why, quote, IO, Text, Terminal
def _tool(fn):
    def run(sh, argv, io):
        try:
            status = yield from fn(sh, argv, io)
        except Failed as e:
            io.err(e.text + "\n")
            status = e.status
        return status or 0
    return run
# ---- curl and wget: they ask the lab's own computers over HTTP ---------------------------------------------------------------------
_WROTE = ("certs conn_id content_type errormsg exitcode filename_effective ftp_entry_path header_json http_code http_connect http_version json local_ip local_port method num_certs num_connects "
          "num_headers num_redirects num_retries onerror proxy_ssl_verify_result proxy_used redirect_url referer remote_ip remote_port response_code scheme size_download size_header size_request "
          "size_upload speed_download speed_upload ssl_verify_result stderr stdout time_appconnect time_connect time_namelookup time_posttransfer time_pretransfer time_queue time_redirect "
          "time_starttransfer time_total tls_earlydata url url_effective urlnum xfer_id").split()
_OTHERS = "dict ftp ftps gopher gophers imap imaps ldap ldaps mqtt pop3 pop3s rtmp rtsp scp sftp smb smbs smtp smtps telnet tftp ws wss".split()
def _url(url):  # a URL as curl and wget complete it: (all of it, scheme, host, port, what is asked of the server)
    if "://" not in url:
        url = "http://" + url
    m = re.match(r"([\w+.-]+)://([^/:?#]*)(?::(\d+))?([^#]*)", url)
    if m and m.group(1).lower() in _OTHERS:
        raise Failed("(the lab's curl and wget speak HTTP only: they have no %s)" % m.group(1).lower(), 1)
    if not m or m.group(1).lower() not in ("http", "https"):
        raise Failed("(1) Protocol \"%s\" not supported" % (m.group(1) if m else url), 1)
    path = m.group(4) if m.group(4)[:1] == "/" else "/" + m.group(4)
    return "%s://%s%s%s" % (m.group(1).lower(), m.group(2), ":" + m.group(3) if m.group(3) else "", path), m.group(1).lower(), m.group(2), int(m.group(3) or (443 if m.group(1).lower() == "https" else 80)), path
# One question and its answer; a redirection is not followed here. heads: [(name, value)] in the order in which they are sent, after Host.
# said: takes what curl -v tells. Gives (status, reason, [(header, value)], body as bytes, "1.1" or "1.0", the server closes, the times of its stages in s).
def _fetch(url, method, data, heads, limit, said=None):
    import http.client, socket
    whole, scheme, host, port, path = _url(url)
    t0 = time.time()
    try:
        ip = socket.gethostbyname(host)
    except OSError:
        raise Failed("(6) Could not resolve host: %s" % host + ("\n(the lab's network ends at its router: nothing of it goes out to the internet)" if "." in host and not host.endswith(".local") else ""), 6)
    t1 = time.time()
    if said:
        said(("" if _numbers(host) else "* Host %s:%d was resolved.\n* IPv6: (none)\n* IPv4: %s\n" % (host, port, ip)) + "*   Trying %s:%d...\n" % (ip, port))
    c = (http.client.HTTPSConnection if scheme == "https" else http.client.HTTPConnection)(host, port, timeout=limit)
    try:
        c.connect()
    except OSError as e:
        ms = int(1000 * (time.time() - t0))
        if "timed out" in str(e):
            raise Failed("(28) Connection timed out after %d milliseconds" % ms, 28)
        if said:
            said("* Failed to connect to %s port %d after %d ms: Could not connect to server\n* closing connection #0\n" % (host, port, ms))
        raise Failed("(7) Failed to connect to %s port %d after %d ms: Could not connect to server" % (host, port, ms), 7)
    t2 = time.time()
    try:
        c.putrequest(method, path, skip_accept_encoding=True)
        for k, v in heads:
            c.putheader(k, v)
        c.endheaders(data)
        if said:
            said("* Connected to %s (%s) port %d\n* using HTTP/1.x\n> %s %s HTTP/1.1\n> Host: %s\n%s> \n%s\n" % (
                 host, ip, port, method, path, host if port == (443 if scheme == "https" else 80) else "%s:%d" % (host, port), "".join(["> %s: %s\n" % kv for kv in heads]),
                 "* upload completely sent off: %d bytes" % len(data) if data else "* Request completely sent off"))
        t3 = time.time()
        r = c.getresponse()
        t4 = time.time()
        got = list(r.headers.items())
        version = "1.0" if r.version == 10 else "1.1"
        if said:
            said("< HTTP/%s %d %s\n%s< \n" % (version, r.status, r.reason, "".join(["< %s: %s\n" % kv for kv in got])))
        body = r.read()
        c.close()
    except http.client.IncompleteRead as e:
        raise Failed("(18) transfer closed with %d bytes remaining to read" % (e.expected or 0), 18)
    except (OSError, http.client.HTTPException) as e:
        if "timed out" in str(e):
            raise Failed("(28) Operation timed out after %d milliseconds with 0 bytes received" % (1000 * (time.time() - t0)), 28)
        raise Failed("(52) Empty reply from server", 52)
    return r.status, r.reason, got, body, version, r.will_close, (t1 - t0, t2 - t0, t3 - t0, t4 - t0, time.time() - t0)
def _five(n):  # a number in five places, as curl's meter has it
    n = int(n)
    if n < 100000:
        return "%5d" % n
    if n < 10000 * 1024:
        return "%4dk" % (n // 1024)
    if n < 100 * 1048576:
        return "%2d.%dM" % (n // 1048576, (n % 1048576) // (1048576 // 10))
    return "%4dM" % (n // 1048576)
_METER = "  % Total    % Received % Xferd  Average Speed   Time    Time     Time  Current\n                                 Dload  Upload   Total   Spent    Left  Speed\n"
def _meter(down, known, up, took):  # the last line of curl's meter: what has come (known: the server said how much it would be), what has gone, in so many s
    clock = lambda s: "%2d:%02d:%02d" % (s // 3600, s // 60 % 60, s % 60) if s > 0 else "--:--:--"
    per = lambda n: int(n / took) if took > 0 else n
    return "\r%3d %s  %3d %s  %3d %s  %s  %s %s %s %s %s\n" % (100 if down + up else 0, _five(down + up), 100 if known and down else 0, _five(down), 100 if up else 0, _five(up), _five(per(down)),
                                                           _five(per(up)), clock(int(took)), clock(int(took)), clock(0), _five(per(down + up)))
def _written(form, v, heads):  # what curl -w writes after a transfer: (to its output, to where its mistakes go)
    out, err = [], []
    to, i, n = out, 0, len(form)
    while i < n:
        c, d = form[i], form[i + 1:i + 2]
        if c == "%" and d == "{":
            end = form.find("}", i)
            if end < 0:
                to.append("%{")
                i += 2
                continue
            name, i = form[i + 2:end], end + 1
            if name == "stderr":
                to = err
            elif name == "stdout":
                to = out
            elif name == "onerror":
                if v["exitcode"] == "0":
                    break
            elif name in v:
                to.append(v[name])
            elif name not in _WROTE and not re.fullmatch(r"urle?\.(fragment|host|options|password|path|port|query|scheme|user|zoneid)", name):
                err.append("curl: unknown --write-out variable: '%s'\n" % name)
        elif c == "%" and form[i + 1:i + 8] in ("header{", "output{"):
            end = form.find("}", i)
            if end < 0:
                to.append(form[i:i + 8])
                i += 8
                continue
            if d == "h":
                to.append(([val for k, val in heads if k.lower() == form[i + 8:end].lower()] + [""])[0])
            i = end + 1
        elif c == "%" and d:
            to.append("%" if d == "%" else c + d)
            i += 2
        elif c == "\\" and d:
            to.append({"r": "\r", "n": "\n", "t": "\t"}.get(d, c + d))
            i += 2
        else:
            to.append(c)
            i += 1
    return "".join(out), "".join(err)
_CURLS = {"--silent": "s", "--show-error": "S", "--include": "i", "--show-headers": "i", "--head": "I", "--location": "L", "--location-trusted": "L", "--fail": "f", "--fail-with-body": "body", "--insecure": "k",
          "--verbose": "v", "--output": "o", "--request": "X", "--data": "d", "--data-ascii": "d", "--data-raw": "raw", "--data-binary": "binary", "--data-urlencode": "urlencode", "--json": "json",
          "--header": "H", "--max-time": "m", "--connect-timeout": "connect", "--user-agent": "A", "--user": "u", "--write-out": "w", "--remote-name": "O", "--get": "G", "--compressed": "k",
          "--no-buffer": "N", "--retry": "retry", "--referer": "e", "--upload-file": "T", "--dump-header": "D", "--globoff": "g", "--progress-bar": "#", "--no-progress-meter": "still", "--ipv4": "4",
          "--http1.1": "k", "--fail-early": "k", "--url": "url", "--max-redirs": "redirs", "--help": "h", "--version": "V"}
_CURL_HELP = """Usage: curl [options...] <url>
 -d, --data <data>           HTTP POST data
 -f, --fail                  Fail fast with no output on HTTP errors
 -h, --help <subject>        Get help for commands
 -o, --output <file>         Write to file instead of stdout
 -O, --remote-name           Write output to file named as remote file
 -i, --show-headers          Show response headers in output
 -s, --silent                Silent mode
 -T, --upload-file <file>    Transfer local FILE to destination
 -u, --user <user:password>  Server user and password
 -A, --user-agent <name>     Send User-Agent <name> to server
 -v, --verbose               Make the operation more talkative
 -V, --version               Show version number and quit

(the lab's curl has besides: -L -I -X -H -w -m -G -e -D -k -S -N -g -4 -# --json --data-raw --data-binary --data-urlencode --fail-with-body
 --connect-timeout --max-redirs --retry --no-progress-meter --url)
"""
)py" R"py(def _data(sh, io, what, whole):  # what curl sends for -d @file: the file, without its line ends unless it is to be sent whole
    if what == "-":
        got = io.inp.read().encode()
    else:
        try:
            f = open(sh.path(what), "rb")
            got = f.read()
            f.close()
        except OSError:
            raise Failed("curl: Failed to open %s\ncurl: option -d: error encountered when reading a file\ncurl: try 'curl --help' or 'curl --manual' for more information" % what, 26)
    return got if whole else got.replace(b"\r", b"").replace(b"\n", b"")
def t_curl(sh, argv, io):
    import urllib.parse
    try:
        o, names = options("curl", argv[1:], "sSiILfkvOgNG#4hV", tuple("oXdHmAuwTeD") + ("raw", "binary", "urlencode", "json", "connect", "retry", "url", "redirs"), _CURLS)
    except Failed as e:
        m = re.search(r"option '?(-[^' ]*)'? requires an argument|requires an argument -- '(.)'", e.text)
        if m:
            raise Failed("curl: option %s: requires parameter\ncurl: try 'curl --help' or 'curl --manual' for more information" % (m.group(1) or "-" + m.group(2)), 2)
        m = re.search(r"unrecognized option '([^']*)'|invalid option -- '(.)'", e.text)
        raise Failed("curl: (the lab's curl has no option %s: 'curl --help' lists what it has)" % (m.group(1) or "-" + m.group(2)), 2)
    if "V" in o:
        yield ("curl 8.14.1 (aarch64-unknown-linux-gnu) libcurl/8.14.1\nRelease-Date: 2025-06-04\nProtocols: file http https\nFeatures: Largefile\n"
               "(the lab's curl: it asks the lab's own computers, and nothing beyond the lab's router)\n")
        return 0
    if "h" in o:
        yield _CURL_HELP
        return 0
    names = o.get("+url", []) + names
    if not names:
        raise Failed("curl: (2) no URL specified\ncurl: try 'curl --help' or 'curl --manual' for more information", 2)
    parts = [_data(sh, io, x[1:], False) if x[:1] == "@" else x.encode() for x in o.get("+d", [])] + [x.encode() for x in o.get("+raw", [])]
    parts += [_data(sh, io, x[1:], True) if x[:1] == "@" else x.encode() for x in o.get("+binary", []) + o.get("+json", [])]
    for x in o.get("+urlencode", []):
        name, eq, val = x.partition("=")
        parts.append(((name + "=" if eq and name else "") + urllib.parse.quote(val if eq else name, safe="")).encode())
    data = (b"" if "json" in o else b"&").join(parts) if parts else None
    if "T" in o:
        data = _data(sh, io, o["T"], True)
    try:
        limit = float(o["m"]) if "m" in o else float(o["connect"]) if "connect" in o else None
        most = int(o.get("redirs", "50"))
    except ValueError:
        raise Failed("curl: option %s: expected a proper numerical parameter\ncurl: try 'curl --help' or 'curl --manual' for more information" % ("-m" if "m" in o else "--max-redirs"), 2)
    # What it sends besides Host, in its own order; what was asked for with -H replaces its own, and "Name:" alone leaves one out.
    own = []
    if "u" in o:
        import base64
        own.append(("Authorization", "Basic " + base64.b64encode((o["u"] if ":" in o["u"] else o["u"] + ":").encode()).decode()))
    own += [("User-Agent", o.get("A", "curl/8.14.1")), ("Accept", "*/*")] + ([("Referer", o["e"])] if "e" in o else [])
    asked = []
    for h in o.get("+H", []) + (["Content-Type: application/json", "Accept: application/json"] if "json" in o else []):
        k, colon, val = h.partition(":")
        if not colon and k[-1:] != ";":
            continue
        k = k.rstrip(";").strip() if not colon else k.strip()
        if [x for x in asked if x[0].lower() == k.lower()] and h in ("Content-Type: application/json", "Accept: application/json"):
            continue
        own = [x for x in own if x[0].lower() != k.lower()]
        if val.strip() or not colon:
            asked.append((k, val.strip()))
    status, number = 0, 0
    for url in names:
        method = o.get("X") or ("HEAD" if "I" in o else "PUT" if "T" in o else "POST" if data is not None and "G" not in o else "GET")
        send = data if "G" not in o else None
        if "G" in o and data is not None:
            url += ("&" if "?" in url else "?") + data.decode()
        began, hops, shown, fail = time.time(), 0, "", None
        code, reason, got, body, version, closes, times, full = 0, "", [], b"", "0", False, (0, 0, 0, 0, 0), url
        while True:
            try:
                if url.lower().startswith("file://"):  # a file of its own: no server is asked
                    try:
                        f = open(url[7:] if url[7:8] == "/" else "/" + url[7:].partition("/")[2], "rb")
                        body = f.read()
                        f.close()
                    except OSError:
                        raise Failed("(37) Couldn't open file %s" % url[7:], 37)
                    break
                full = _url(url)[0]
                heads = own + asked + ([("Content-Length", str(len(send)))] if send is not None else [])
                if send is not None and method != "PUT" and not [x for x in asked if x[0].lower() == "content-type"]:
                    heads.append(("Content-Type", "application/x-www-form-urlencoded"))
                code, reason, got, body, version, closes, times = _fetch(url, method, send, heads, limit, io.err if "v" in o else None)
            except Failed as e:
                fail = e
                break
            shown += "HTTP/%s %d %s\r\n%s\r\n" % (version, code, reason, "".join(["%s: %s\r\n" % kv for kv in got]))
            where = ([val for k, val in got if k.lower() == "location"] + [""])[0]
            if "L" not in o or code not in (301, 302, 303, 307, 308) or not where:
                break
            hops += 1
            if hops > most:
                fail = Failed("(47) Maximum (%d) redirects followed" % most, 47)
                break
            if "v" in o:
                io.err("* Ignoring the response-body\n%s* Issue another request to this URL: '%s'\n" % ("* shutting down connection #0\n" if closes else "", urllib.parse.urljoin(full, where)))
            url = urllib.parse.urljoin(full, where)
            if "X" not in o and (code == 303 or method == "POST") and code != 307 and code != 308 and method != "HEAD":
                method, send = "GET", None
        took = time.time() - began
        if fail is None and ("f" in o or "body" in o) and code >= 400:
            fail = Failed("(22) The requested URL returned error: %d" % code, 22)
        gives = fail is None or (fail.status == 22 and "body" in o)  # the answer is given out
        target = o.get("o") or (full.split("?")[0].rstrip("/").rsplit("/", 1)[-1] if "O" in o else None)
        text = body if gives and "I" not in o else b""
        if "D" in o and o["D"] != "-" and gives:
            try:
                f = open(sh.path(o["D"]), "wb")
                f.write(shown.encode())
                f.close()
            except OSError as e:
                io.err("curl: Failed to open %s\n" % o["D"])
        head = shown if gives and ("i" in o or "I" in o or o.get("D") == "-") else ""
        still = "s" in o or "still" in o or (io.out == 0 and not (target and target != "-"))
        if target and target != "-" and gives:
            try:
                f = open(sh.path(target), "wb")
                f.write(head.encode() + text)
                f.close()
            except OSError as e:
                fail = Failed("(23) Failure writing output to destination, passed %d returned 4294967295" % len(text), 23)
                io.err("Warning: Failed to open the file %s: %s\n" % (target, why(e)))
        elif head or text:
            yield head + text.decode("utf-8", "replace")
        if not still:
            known = [1 for k, val in got if k.lower() == "content-length"]
            io.err(_METER + (_meter(len(body), bool(known), len(send) if send else 0, took) if gives else _meter(0, False, 0, took)))
        if "v" in o and fail is None and code:
            io.err("* shutting down connection #0\n" if closes else "* Connection #0 to host %s left intact\n" % _url(full)[2])
        if fail is not None and ("s" not in o or "S" in o):
            io.err("curl: " + fail.text + "\n")
        if "w" in o:
            form = o["w"]
            if form[:1] == "@":
                form = io.inp.read() if form == "@-" else _data(sh, io, form[1:], True).decode("utf-8", "replace")
            six = lambda s: "%d.%06d" % (int(s), int(round((s - int(s)) * 1e6)) % 1000000)
            there = fail is None or fail.status in (22, 47, 18)
            host = _url(full)[2] if there and code else ""
            v = {"http_code": "%03d" % code, "response_code": "%03d" % code, "http_connect": "000", "http_version": version if code else "0", "exitcode": str(fail.status if fail is not None else 0),
                 "errormsg": fail.text.partition(") ")[2] if fail is not None else "", "method": method, "num_redirects": str(min(hops, most)), "url": names[number], "url_effective": full,
                 "urlnum": str(number), "content_type": ([val for k, val in got if k.lower() == "content-type"] + [""])[0], "size_download": str(len(body)), "size_upload": str(len(send) if send else 0),
                 "size_header": str(len(shown.encode())),
                 "speed_download": str(int(len(body) / took) if took > 0 else len(body)), "speed_upload": str(int((len(send) if send else 0) / took) if took > 0 else 0),
                 "time_namelookup": six(times[0]), "time_connect": six(times[1]), "time_appconnect": six(0), "time_pretransfer": six(times[2]), "time_starttransfer": six(times[3]), "time_redirect": six(0),
                 "time_total": six(took), "remote_ip": _resolve(host) if host else "", "remote_port": str(_url(full)[3]) if host else "-1", "scheme": _url(full)[1] if host else "",
                 "redirect_url": urllib.parse.urljoin(full, ([val for k, val in got if k.lower() == "location"] + [""])[0]) if code in (301, 302, 303, 307, 308) and "L" not in o else "",
                 "filename_effective": target or "", "num_headers": str(len(got))}
            out, err = _written(form, v, got)
            if err:
                io.err(err)
            if out:
                yield out
        status = fail.status if fail is not None else 0
        number += 1
    return status
)py" R"py(def _numbers(host):
    return re.fullmatch(r"\d+\.\d+\.\d+\.\d+", host) is not None
def _resolve(host):
    import socket
    try:
        return socket.gethostbyname(host)
    except OSError:
        return ""
def _resolved(host):  # wget's line about a name; none for an address
    import socket
    return "" if _numbers(host) else "Resolving %s (%s)... %s\n" % (host, host, socket.gethostbyname(host))
def _called(host):
    import socket
    return host if _numbers(host) else "%s (%s)|%s|" % (host, host, socket.gethostbyname(host))
def _human(n, least, places):  # a size as wget shortens it: 1.2K, 15K
    if n < 1024:
        return "%d" % n
    val, unit = n / 1024.0, 0
    while val >= 1024 and unit < 3:
        val, unit = val / 1024.0, unit + 1
    return ("%." + str(places if val < least else 0) + "f%s") % (val, "KMGT"[unit])
_WGET_HELP = """GNU Wget 1.25.0, a non-interactive network retriever.
Usage: wget [OPTION]... [URL]...

(the lab's wget has these of its options)
  -V,  --version                   display the version of Wget and exit
  -h,  --help                      print this help
  -q,  --quiet                     quiet (no output)
  -O,  --output-document=FILE      write documents to FILE
  -P,  --directory-prefix=PREFIX   save files to PREFIX/..
  -T,  --timeout=SECONDS           set all timeout values to SECONDS
  -t,  --tries=NUMBER              set number of retries to NUMBER (0 unlimits)
  -S,  --server-response           print server response
  -U,  --user-agent=AGENT          identify as AGENT instead of Wget/VERSION
       --spider                    don't download anything
       --max-redirect              maximum redirections allowed per page
       --no-check-certificate      don't validate the server's certificate
"""
def t_wget(sh, argv, io):
    import urllib.parse
    o, names = options("wget", argv[1:], "qcSNrkvVh", tuple("OTtPU") + ("redirect",), {"--quiet": "q", "--output-document": "O", "--timeout": "T", "--tries": "t", "--directory-prefix": "P", "--server-response": "S",
                                                                                   "--no-check-certificate": "k", "--user-agent": "U", "--spider": "Z", "--continue": "c", "--max-redirect": "redirect",
                                                                                   "--version": "V", "--help": "h", "--no-verbose": "q", "--verbose": "v"})
    if "V" in o:
        yield "GNU Wget 1.25.0 built on linux-gnu.\n\n(the lab's wget: it asks the lab's own computers, and nothing beyond the lab's router)\n"
        return 0
    if "h" in o:
        yield _WGET_HELP
        return 0
    if not names:
        raise Failed("wget: missing URL\nUsage: wget [OPTION]... [URL]...\n\nTry `wget --help' for more options.", 1)
    say = (lambda text: None) if "q" in o else io.err
    status = 0
    if "Z" in o:
        say("Spider mode enabled. Check if remote file exists.\n")
    for url in names:
        full, hops, known, fail = url if "://" in url else "http://" + url, 0, [], None
        first = full
        while True:
            try:
                host, port = _url(full)[2], str(_url(full)[3])
            except Failed as e:
                if e.text[:2] == "(t":
                    raise Failed("wget: " + e.text, 1)
                say("%s: Unsupported scheme \u2018%s\u2019.\n" % (full, full.partition("://")[0]))
                fail = 1
                break
            say("--%s--  %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), full))
            try:
                began = time.time()
                code, reason, heads, body, version, closes, times = _fetch(full, "HEAD" if "Z" in o else "GET", None, [("User-Agent", o.get("U", "Wget/1.25.0")), ("Accept", "*/*"), ("Accept-Encoding", "identity"),
                                                                                                                  ("Connection", "Keep-Alive")], float(o["T"]) if "T" in o else None)
                took = max(1e-4, time.time() - began)
            except Failed as e:
                say("Resolving %s (%s)... failed: Name or service not known.\nwget: unable to resolve host address \u2018%s\u2019\n" % (host, host, host) if e.status == 6 else
                    "%sConnecting to %s:%s... failed: %s.\n" % ("" if host in known else _resolved(host), _called(host), port, "Connection timed out" if e.status == 28 else "Connection refused") if e.status in (7, 28) else
                    "%sConnecting to %s:%s... connected.\nHTTP request sent, awaiting response... No data received.\n" % ("" if host in known else _resolved(host), _called(host), port))
                fail = 4
                break
            say("%sConnecting to %s:%s... connected.\nHTTP request sent, awaiting response... %s\n" % ("" if host in known else _resolved(host), _called(host), port, "" if "S" in o else "%d %s" % (code, reason)))
            if "S" in o:  # (what the server answered is shown also when nothing else is)
                io.err("  HTTP/%s %d %s\n%s" % (version, code, reason, "".join(["  %s: %s\n" % kv for kv in heads])))
            known.append(host)
            where = ([v for k, v in heads if k.lower() == "location"] + [""])[0]
            if code not in (301, 302, 303, 307, 308) or not where:
                break
            hops += 1
            if hops > int(o.get("redirect", "20")):
                say("%d redirections exceeded.\n" % int(o.get("redirect", "20")))
                fail = 8
                break
            say("Location: %s [following]\n" % where)
            full = urllib.parse.urljoin(full, where)
        if fail:
            status = fail
            continue
        kind = ([v for k, v in heads if k.lower() == "content-type"] + ["text/html"])[0].split(";")[0]
        size = ([v for k, v in heads if k.lower() == "content-length"] + [""])[0]
        if code >= 400:
            say("Remote file does not exist -- broken link!!!\n" if "Z" in o else "%s ERROR %d: %s.\n\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), code, reason))
            status = 8
            continue
        length = "Length: %s [%s]\n" % ("%s (%s)" % (size, _human(int(size), 10, 1)) if size.isdigit() and int(size) >= 1024 else size if size.isdigit() else "unspecified", kind)
        if "Z" in o:
            say(length + ("Remote file exists and could contain further links,\nbut recursion is disabled -- not retrieving.\n\n" if kind == "text/html" else "Remote file exists.\n\n"))
            continue
        name = o.get("O") or (first.split("?")[0].rstrip("/").rsplit("/", 1)[-1] if first.count("/") > 2 and not first.split("?")[0].endswith("/") else "index.html")
        if name == "-":
            say(length + "Saving to: \u2018STDOUT\u2019\n\n")
            yield body.decode("utf-8", "replace")
            say("%-19s 100%%[===================>] %7s  --.-KB/s    in %ss   \n\n%s (%s) - written to stdout [%d%s]\n\n" % ("-", _human(len(body), 1000, 2), _spent(took), time.strftime("%Y-%m-%d %H:%M:%S"),
                _rate(len(body), took), len(body), "/" + size if size.isdigit() else ""))
            continue
        path = sh.path((o["P"].rstrip("/") + "/" if "P" in o else "") + name)
        if "O" not in o and "c" not in o and "N" not in o:  # a file that is there is kept: the new one gets a number
            again = 0
            while os.path.exists(path + (".%d" % again if again else "")):
                again += 1
            path, name = path + (".%d" % again if again else ""), name + (".%d" % again if again else "")
        try:
            f = open(path, "wb")
            f.write(body)
            f.close()
        except OSError as e:
            say("%s: %s\n\nCannot write to \u2018%s\u2019 (%s).\n" % (name, why(e), name, why(e)))
            status = 3
            continue
        shown = (o["P"].rstrip("/") + "/" if "P" in o else "") + name
        say("%sSaving to: \u2018%s\u2019\n\n%-19s 100%%[===================>] %7s  --.-KB/s    in %ss   \n\n%s (%s) - \u2018%s\u2019 saved [%d%s]\n\n" % (
            length, shown, name[:19], _human(len(body), 1000, 2), _spent(took), time.strftime("%Y-%m-%d %H:%M:%S"), _rate(len(body), took), shown, len(body), "/" + size if size.isdigit() else ""))
    return status
def _spent(s):  # wget: a time with one place that counts
    return "%.0f" % s if s >= 9.95 else "%.1f" % s if s >= 0.95 else "%.1g" % s if s >= 0.001 else "0.001" if s >= 0.0005 else "0"
def _rate(size, took):  # wget: how fast it came
    r, unit = size / took, 0
    while r >= 1024 and unit < 3:
        r, unit = r / 1024.0, unit + 1
    return ("%." + str(0 if r >= 99.95 else 1 if r >= 9.995 else 2) + "f %s") % (r, ("B/s", "KB/s", "MB/s", "GB/s")[unit])
TABLE = {"curl": _tool(t_curl), "wget": _tool(t_wget)}
)py", nullptr},
    {"_toola", kPi, R"py(
import os, re, math, random, _linux
import _bashx
from _bashx import Failed, IO, Text, Exit, why
# awk: a small language for working on text line by line and field by field.
_CLASSES = {"alpha": "a-zA-Z", "digit": "0-9", "alnum": "a-zA-Z0-9", "upper": "A-Z", "lower": "a-z", "space": " \\t\\n\\r\\f\\v", "blank": " \\t", "punct": "!-/:-@\\[-`{-~", "xdigit": "0-9A-Fa-f"}
def classes(rx):  # [[:alpha:]] as re has it
    return re.sub(r"\[:(\w+):\]", lambda m: _CLASSES.get(m.group(1), ""), rx) if "[:" in rx else rx
_NUM = re.compile(r"\s*[-+]?(\d+\.?\d*([eE][-+]?\d+)?|\.\d+([eE][-+]?\d+)?)")
_WHOLE = re.compile(r"\s*[-+]?(\d+\.?\d*([eE][-+]?\d+)?|\.\d+([eE][-+]?\d+)?)\s*$")
def num(v):
    if not isinstance(v, str):
        return v
    m = _NUM.match(v)
    if not m:
        return 0
    f = float(m.group(0))
    return int(f) if f == int(f) and abs(f) < 1e15 else f
def text(v):
    if isinstance(v, str):
        return v
    if isinstance(v, bool):
        return "1" if v else "0"
    if isinstance(v, int) or (v == int(v) and abs(v) < 1e15):
        return "%d" % v
    return "%.6g" % v
def numeric(v):
    return not isinstance(v, str) or v == "" or _WHOLE.match(v) is not None
def truth(v):
    if isinstance(v, str):
        return (num(v) != 0) if v != "" and _WHOLE.match(v) else v != ""
    return v != 0
def compare(a, b):  # -1, 0, 1
    if numeric(a) and numeric(b) and not (a == "" and b == ""):
        a, b = num(a), num(b)
    else:
        a, b = text(a), text(b)
    return -1 if a < b else 1 if a > b else 0
_KEYS = ("BEGIN", "END", "function", "func", "if", "else", "while", "for", "do", "break", "continue", "next", "exit", "return", "delete", "in", "getline", "print", "printf")
_FUNCS = ("length", "substr", "index", "split", "sub", "gsub", "match", "sprintf", "toupper", "tolower", "int", "sqrt", "sin", "cos", "atan2", "exp", "log", "rand", "srand", "system", "close", "fflush")
_ESC = {"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "/": "/", "a": "\a", "b": "\b", "f": "\f", "v": "\v"}
_OPS = ("**=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "^=", "==", "<=", ">=", "!=", "!~", ">>", "**")
class Wrong(Exception):
    pass
def lex(src):  # [(kind, value)]: num str re name func key op nl
    out, i, n = [], 0, len(src)
    def operand():
        return bool(out) and (out[-1][0] in ("num", "str", "name", "re") or out[-1][1] in (")", "]", "$", "++", "--") or (out[-1][0] == "key" and out[-1][1] == "getline"))
    while i < n:
        c = src[i]
        if c in " \t\r":
            i += 1
        elif c == "\\" and i + 1 < n and src[i + 1] == "\n":
            i += 2
        elif c == "#":
            while i < n and src[i] != "\n":
                i += 1
        elif c == "\n":
            out.append(("nl", "\n"))
            i += 1
        elif c == '"':
            j, s = i + 1, ""
            while j < n and src[j] != '"':
                if src[j] == "\\" and j + 1 < n:
                    j += 1
                    s += _ESC.get(src[j], "\\" + src[j])
                else:
                    s += src[j]
                j += 1
            if j >= n:
                raise Wrong("non-terminated string %s..." % src[i:i + 10])
            out.append(("str", s))
            i = j + 1
        elif c == "/" and not operand():
            j, s = i + 1, ""
            while j < n and src[j] != "/":
                if src[j] == "\\" and j + 1 < n and src[j + 1] == "/":
                    j += 1
                    s += "/"
                elif src[j] == "\\" and j + 1 < n:
                    s += src[j:j + 2]
                    j += 1
                elif src[j] == "[":  # a slash between brackets does not end it
                    k = src.find("]", j + 2)
                    k = j if k < 0 else k
                    s += src[j:k + 1]
                    j = k
                elif src[j] == "\n":
                    raise Wrong("newline in regex %s..." % src[i:i + 10])
                else:
                    s += src[j]
                j += 1
            if j >= n:
                raise Wrong("non-terminated regular expression %s..." % src[i:i + 10])
            out.append(("re", s))
            i = j + 1
        elif c.isdigit() or (c == "." and i + 1 < n and src[i + 1].isdigit()):
            m = re.match(r"0[xX][0-9a-fA-F]+|\d+\.?\d*([eE][-+]?\d+)?|\.\d+([eE][-+]?\d+)?", src[i:])
            t = m.group(0)
            v = int(t, 16) if t[:2] in ("0x", "0X") else float(t)
            out.append(("num", int(v) if v == int(v) and abs(v) < 1e15 else v))
            i += len(t)
        elif c.isalpha() or c == "_":
            j = i
            while j < n and (src[j].isalnum() or src[j] == "_"):
                j += 1
            w = src[i:j]
            if w in _KEYS:
                out.append(("key", "function" if w == "func" else w))
            elif w in _FUNCS:
                out.append(("builtin", w))
            elif j < n and src[j] == "(":
                out.append(("func", w))
            else:
                out.append(("name", w))
            i = j
        else:
            op = c
            for two in _OPS:
                if src.startswith(two, i):
                    op = two
                    break
            if op not in _OPS and c not in "{}()[];,+-*/%^!<>|?:~$=":
                raise Wrong("syntax error at source line 1\n context is\n\t%s >>> %s <<<" % (src[max(0, i - 10):i], c))
            out.append(("op", {"**": "^", "**=": "^="}.get(op, op)))
            i += len(op)
    out.append(("eof", ""))
    return out
class Parser:
    def __init__(self, toks):
        self.t, self.i, self.funcs = toks, 0, {}
    def peek(self, k=0):
        return self.t[min(self.i + k, len(self.t) - 1)]
    def at(self, value, kind=None):
        t = self.peek()
        return t[1] == value and t[0] in ((kind,) if kind else ("op", "key"))
    def take(self, value=None):
        t = self.peek()
        if value is not None and not (t[1] == value and t[0] in ("op", "key", "nl")):
            raise Wrong("syntax error at or near %s" % (t[1].replace("\n", "end of line") or "end of file"))
        self.i += 1
        return t
    def lines(self):
        while self.peek()[0] == "nl" or self.at(";"):
            self.i += 1
    def nls(self):
        while self.peek()[0] == "nl":
            self.i += 1
    def program(self):
        rules = []
        self.lines()
        while self.peek()[0] != "eof":
            if self.at("function"):
                self.take()
                name = self.take()[1]
                self.take("(")
                params = []
                while not self.at(")"):
                    params.append(self.take()[1])
                    if self.at(","):
                        self.take()
                        self.nls()
                self.take(")")
                self.nls()
                self.funcs[name] = (params, self.block())
            else:
                pat = None
                if self.at("BEGIN") or self.at("END"):
                    pat = (self.take()[1],)
                elif not self.at("{"):
                    pat = ("expr", self.expr())
                    if self.at(","):
                        self.take()
                        self.nls()
                        pat = ("range", pat[1], self.expr())
                body = self.block() if self.at("{") else None
                if pat and pat[0] in ("BEGIN", "END") and body is None:
                    raise Wrong("syntax error: %s needs an action" % pat[0])
                rules.append((pat, body))
            self.lines()
        return rules
    def block(self):
        self.take("{")
        out = []
        self.lines()
        while not self.at("}"):
            if self.peek()[0] == "eof":
                raise Wrong("syntax error at or near end of file")
            out.append(self.statement())
            self.lines()
        self.take("}")
        return ("block", out)
    def simple(self):  # a statement that stands between the brackets of for, too
        if self.at("print") or self.at("printf"):
            kind = self.take()[1]
            args = []
            if not (self.at(";") or self.at("}") or self.at(">") or self.at(">>") or self.at("|") or self.peek()[0] in ("nl", "eof")):
                paren = self.at("(")
                mark = self.i
                if paren:  # print (a, b) > "file"
                    self.take()
                    args = self.exprs(False)
                    if not self.at(")"):
                        args = None
                    else:
                        self.take()
                        if not (self.at(";") or self.at("}") or self.at(">") or self.at(">>") or self.at("|") or self.peek()[0] in ("nl", "eof")):
                            args = None
                    if args is None:
                        self.i = mark
                if not paren or args is None:
                    args = self.exprs(True)
            how, to = None, None
            if self.at(">") or self.at(">>") or self.at("|"):
                how = self.take()[1]
                to = self.concat(True)
            return (kind, args, how, to)
        if self.at("delete"):
            self.take()
            name = self.take()[1]
            if self.at("["):
                self.take()
                keys = self.exprs(False)
                self.take("]")
                return ("delete", name, keys)
            return ("delete", name, None)
        return ("expr", self.expr())
)py" R"py(    def end(self):
        if self.at(";") or self.peek()[0] == "nl":
            self.i += 1
        elif not (self.at("}") or self.peek()[0] == "eof"):
            raise Wrong("syntax error at or near %s" % (self.peek()[1].replace("\n", "end of line") or "end of file"))
    def statement(self):
        if self.at("{"):
            return self.block()
        if self.at("if"):
            self.take()
            self.take("(")
            c = self.expr()
            self.take(")")
            self.nls()
            a = self.statement()
            mark = self.i
            self.lines()
            if self.at("else"):
                self.take()
                self.nls()
                return ("if", c, a, self.statement())
            self.i = mark
            return ("if", c, a, None)
        if self.at("while"):
            self.take()
            self.take("(")
            c = self.expr()
            self.take(")")
            if self.at(";"):
                self.take()
                return ("while", c, ("block", []))
            self.nls()
            return ("while", c, self.statement())
        if self.at("do"):
            self.take()
            self.nls()
            body = self.statement()
            self.lines()
            self.take("while")
            self.take("(")
            c = self.expr()
            self.take(")")
            self.end()
            return ("do", body, c)
        if self.at("for"):
            self.take()
            self.take("(")
            if self.peek()[0] == "name" and self.peek(1) == ("key", "in") and self.peek(3) == ("op", ")"):
                var = self.take()[1]
                self.take("in")
                arr = self.take()[1]
                self.take(")")
                self.nls()
                return ("forin", var, arr, self.statement())
            init = None if self.at(";") else self.simple()
            self.take(";")
            self.nls()
            c = None if self.at(";") else self.expr()
            self.take(";")
            self.nls()
            step = None if self.at(")") else self.simple()
            self.take(")")
            if self.at(";"):
                self.take()
                return ("for", init, c, step, ("block", []))
            self.nls()
            return ("for", init, c, step, self.statement())
        for word in ("break", "continue", "next"):
            if self.at(word):
                self.take()
                self.end()
                return (word,)
        if self.at("exit") or self.at("return"):
            word = self.take()[1]
            e = None if (self.at(";") or self.at("}") or self.peek()[0] in ("nl", "eof")) else self.expr()
            self.end()
            return (word, e)
        if self.at(";"):
            self.take()
            return ("block", [])
        s = self.simple()
        self.end()
        return s
    def exprs(self, nogt):
        out = [self.expr(nogt)]
        while self.at(","):
            self.take()
            self.nls()
            out.append(self.expr(nogt))
        return out
    def expr(self, nogt=False):
        left = self.ternary(nogt)
        if self.peek()[0] == "op" and self.peek()[1] in ("=", "+=", "-=", "*=", "/=", "%=", "^=") and left[0] in ("var", "idx", "field"):
            op = self.take()[1]
            self.nls()
            return ("assign", op, left, self.expr(nogt))
        return left
    def ternary(self, nogt):
        c = self.orx(nogt)
        if self.at("?"):
            self.take()
            self.nls()
            a = self.expr(nogt)
            self.nls()
            self.take(":")
            self.nls()
            return ("cond", c, a, self.expr(nogt))
        return c
    def orx(self, nogt):
        a = self.andx(nogt)
        while self.at("||"):
            self.take()
            self.nls()
            a = ("or", a, self.andx(nogt))
        return a
    def andx(self, nogt):
        a = self.inx(nogt)
        while self.at("&&"):
            self.take()
            self.nls()
            a = ("and", a, self.inx(nogt))
        return a
    def inx(self, nogt):
        a = self.matchx(nogt)
        while self.at("in"):
            self.take()
            a = ("in", [a], self.take()[1])
        return a
    def matchx(self, nogt):
        a = self.cmp(nogt)
        while self.at("~") or self.at("!~"):
            neg = self.take()[1] == "!~"
            a = ("match", neg, a, self.cmp(nogt))
        return a
    def cmp(self, nogt):
        a = self.concat(nogt)
        t = self.peek()
        if t[0] == "op" and t[1] in ("<", "<=", "==", "!=", ">=") or (t == ("op", ">") and not nogt):
            op = self.take()[1]
            return ("cmp", op, a, self.concat(nogt))
        if t == ("op", "|") and self.peek(1) == ("key", "getline"):
            while self.at("|") and self.peek(1) == ("key", "getline"):
                self.take()
                self.take()
                a = ("pipeget", a, self.lvalue() if self.peek()[0] == "name" or self.at("$") else None)
        return a
    def concat(self, nogt):
        a = self.add()
        while self.peek()[0] in ("num", "str", "name", "func", "builtin", "re") or self.at("$") or self.at("(") or self.at("!") or (self.at("-") and False) or self.at("++") or self.at("--"):
            if self.peek()[0] == "builtin" and self.peek()[1] == "getline":
                break
            a = ("cat", a, self.add())
        return a
    def add(self):
        a = self.mul()
        while self.at("+") or self.at("-"):
            op = self.take()[1]
            a = ("bin", op, a, self.mul())
        return a
    def mul(self):
        a = self.unary()
        while self.at("*") or self.at("/") or self.at("%"):
            op = self.take()[1]
            a = ("bin", op, a, self.unary())
        return a
    def unary(self):
        if self.at("!"):
            self.take()
            return ("not", self.unary())
        if self.at("-"):
            self.take()
            return ("neg", self.unary())
        if self.at("+"):
            self.take()
            return ("pos", self.unary())
        return self.power()
    def power(self):
        a = self.postfix()
        if self.at("^"):
            self.take()
            return ("bin", "^", a, self.unary_power())
        return a
    def unary_power(self):  # 2 ^ -1
        if self.at("-"):
            self.take()
            return ("neg", self.unary_power())
        return self.power()
    def postfix(self):
        if self.at("++") or self.at("--"):
            op = self.take()[1]
            return ("pre", op, self.lvalue())
        a = self.primary()
        if a[0] in ("var", "idx", "field") and (self.at("++") or self.at("--")):
            return ("post", self.take()[1], a)
        return a
    def lvalue(self):
        if self.at("$"):
            self.take()
            return ("field", self.primary_field())
        name = self.take()
        if name[0] != "name":
            raise Wrong("syntax error at or near %s" % (name[1].replace("\n", "end of line") or "end of file"))
        if self.at("["):
            self.take()
            keys = self.exprs(False)
            self.take("]")
            return ("idx", name[1], keys)
        return ("var", name[1])
    def primary_field(self):  # what follows a $
        if self.at("++") or self.at("--"):
            op = self.take()[1]
            return ("pre", op, self.lvalue())
        if self.at("-"):
            self.take()
            return ("neg", self.primary_field())
        return self.primary()
    def primary(self):
        t = self.take()
        if t[0] == "num":
            return ("num", t[1])
        if t[0] == "str":
            return ("str", t[1])
        if t[0] == "re":
            return ("re", t[1])
        if t == ("op", "$"):
            return ("field", self.primary_field())
        if t == ("op", "("):
            first = self.expr()
            if self.at(","):  # (i, j) in a
                keys = [first]
                while self.at(","):
                    self.take()
                    keys.append(self.expr())
                self.take(")")
                self.take("in")
                return ("in", keys, self.take()[1])
            self.take(")")
            return ("group", first)
        if t[0] == "name":
            if self.at("["):
                self.take()
                keys = self.exprs(False)
                self.take("]")
                return ("idx", t[1], keys)
            return ("var", t[1])
        if t[0] in ("func", "builtin"):
            args = []
            if self.at("("):
                self.take()
                self.nls()
                if not self.at(")"):
                    args = self.exprs(False)
                self.nls()
                self.take(")")
            elif t[0] == "func" or t[1] != "length":
                raise Wrong("syntax error: ( expected after %s" % t[1])
            return ("call", t[1], args)
        if t == ("key", "getline"):
            var = self.lvalue() if self.peek()[0] == "name" or self.at("$") else None
            src = None
            if self.at("<"):
                self.take()
                src = self.postfix()
            return ("getline", var, src)
        raise Wrong("syntax error at or near %s" % (t[1].replace("\n", "end of line") or "end of file"))
)py" R"py(class _Next(Exception):
    pass
class _Break(Exception):
    pass
class _Continue(Exception):
    pass
class _Exit(Exception):
    def __init__(self, code):
        self.code = code
class _Return(Exception):
    def __init__(self, value):
        self.value = value
class Awk:
    def __init__(self, sh, io, rules, funcs):
        self.sh, self.io, self.rules, self.funcs = sh, io, rules, funcs
        self.g = {"FS": " ", "OFS": " ", "ORS": "\n", "RS": "\n", "NR": 0, "NF": 0, "FNR": 0, "FILENAME": "", "SUBSEP": "\x1c", "RSTART": 0, "RLENGTH": -1, "OFMT": "%.6g", "CONVFMT": "%.6g",
                  "ENVIRON": dict([kv.split("=", 1) for kv in sh.environ()])}
        self.frames, self.fields, self.out, self.files, self.pipes, self.rx, self.records, self.inputs, self.ranges = [], [""], [], {}, {}, {}, None, {}, {}
    # ---- values
    def regex(self, s):
        r = self.rx.get(s)
        if r is None:
            try:
                r = self.rx[s] = re.compile(classes(s))
            except re.error:
                raise Failed("awk: illegal primary in regular expression %s" % s, 2)
        return r
    def where(self, name):
        return self.frames[-1] if self.frames and name in self.frames[-1] else self.g
    def array(self, name):
        d = self.where(name)
        if not isinstance(d.get(name), dict):
            d[name] = {}
        return d[name]
    def record(self, s):
        self.fields = [s] + self.split(s)
        self.g["NF"] = len(self.fields) - 1
    def split(self, s, fs=None):
        fs = text(self.g["FS"]) if fs is None else fs
        if fs == " ":
            return s.split()
        if s == "":
            return []
        if self.g["RS"] == "" and fs != "\n" and len(fs) == 1:
            return re.split("[" + re.escape(fs) + "\n]", s)
        if len(fs) == 1 and fs != "\\":
            return s.split(fs) if fs != "\t" or True else s.split("\t")
        return self.regex(fs).split(s)
    def get_field(self, k):
        k = int(num(k))
        if k < 0:
            raise Failed("awk: trying to access out of range field %d" % k, 2)
        return self.fields[k] if k < len(self.fields) else ""
    def set_field(self, k, v):
        k = int(num(k))
        if k == 0:
            return self.record(text(v))
        while len(self.fields) <= k:
            self.fields.append("")
        self.fields[k] = text(v)
        self.g["NF"] = len(self.fields) - 1
        self.fields[0] = text(self.g["OFS"]).join(self.fields[1:])
    def key(self, keys):
        return text(self.g["SUBSEP"]).join([text(self.ev(k)) for k in keys])
    def load(self, lv):
        if lv[0] == "var":
            v = self.where(lv[1]).get(lv[1], "")
            return v if not isinstance(v, dict) else ""
        if lv[0] == "idx":
            a = self.array(lv[1])
            k = self.key(lv[2])
            if k not in a:
                a[k] = ""
            return a[k]
        return self.get_field(self.ev(lv[1]))
    def store(self, lv, v):
        if lv[0] == "var":
            self.where(lv[1])[lv[1]] = v
            if lv[1] == "NF" and not self.frames:
                n = int(num(v))
                self.fields = (self.fields + [""] * n)[:n + 1]
                self.fields[0] = text(self.g["OFS"]).join(self.fields[1:])
        elif lv[0] == "idx":
            self.array(lv[1])[self.key(lv[2])] = v
        else:
            self.set_field(self.ev(lv[1]), v)
        return v
    # ---- expressions
    def ev(self, e):
        k = e[0]
        if k == "num" or k == "str":
            return e[1]
        if k == "var" or k == "idx" or k == "field":
            return self.load(e)
        if k == "group":
            return self.ev(e[1])
        if k == "re":
            return 1 if self.regex(e[1]).search(self.fields[0]) else 0
        if k == "cat":
            return text(self.ev(e[1])) + text(self.ev(e[2]))
        if k == "bin":
            a, b = num(self.ev(e[2])), num(self.ev(e[3]))
            op = e[1]
            if op == "+":
                return a + b
            if op == "-":
                return a - b
            if op == "*":
                return a * b
            if op == "/":
                if b == 0:
                    raise Failed("awk: division by zero", 2)
                r = a / b
                return int(r) if r == int(r) and abs(r) < 1e15 else r
            if op == "%":
                if b == 0:
                    raise Failed("awk: division by zero in %", 2)
                return math.fmod(a, b) if isinstance(a, float) or isinstance(b, float) else int(math.fmod(a, b))
            r = float(a) ** b
            return int(r) if r == int(r) and abs(r) < 1e15 else r
        if k == "cmp":
            c = compare(self.ev(e[2]), self.ev(e[3]))
            op = e[1]
            return 1 if (c < 0 if op == "<" else c <= 0 if op == "<=" else c == 0 if op == "==" else c != 0 if op == "!=" else c > 0 if op == ">" else c >= 0) else 0
        if k == "match":
            hit = self.regex(e[3][1] if e[3][0] == "re" else text(self.ev(e[3]))).search(text(self.ev(e[2]))) is not None
            return 1 if hit != e[1] else 0
        if k == "and":
            return 1 if truth(self.ev(e[1])) and truth(self.ev(e[2])) else 0
        if k == "or":
            return 1 if truth(self.ev(e[1])) or truth(self.ev(e[2])) else 0
        if k == "not":
            return 0 if truth(self.ev(e[1])) else 1
        if k == "neg":
            return -num(self.ev(e[1]))
        if k == "pos":
            return num(self.ev(e[1]))
        if k == "cond":
            return self.ev(e[2]) if truth(self.ev(e[1])) else self.ev(e[3])
        if k == "assign":
            v = self.ev(e[3])
            if e[1] != "=":
                v = self.ev(("bin", e[1][0], ("num", num(self.load(e[2]))), ("num", num(v))))
            return self.store(e[2], v)
        if k == "pre" or k == "post":
            old = num(self.load(e[2]))
            new = old + (1 if e[1] == "++" else -1)
            self.store(e[2], new)
            return new if k == "pre" else old
        if k == "in":
            d = self.where(e[2]).get(e[2])
            return 1 if isinstance(d, dict) and self.key(e[1]) in d else 0
        if k == "call":
            return self.call(e[1], e[2])
        if k == "getline":
            return self.getline(e[1], e[2])
        if k == "pipeget":
            cmd = text(self.ev(e[1]))
            if cmd not in self.inputs:
                self.inputs[cmd] = self.shell(cmd)[1].splitlines()
            rows = self.inputs[cmd]
            if not rows:
                return 0
            line = rows.pop(0)
            if e[2] is None:
                self.record(line)
                self.g["NR"] = num(self.g["NR"]) + 1
            else:
                self.store(e[2], line)
            return 1
        raise Failed("awk: (the lab's awk does not know this: %s)" % k, 2)
    def shell(self, cmd, data=None):  # (what it ends with, what it gives out)
        sub = self.sh.fork()
        try:
            out = "".join(list(sub.lines(cmd, IO(Text(data) if data is not None else self.io.inp, None, self.io.err, self.io.errfd))))
        except Exit as e:
            return e.status, ""
        except Exception as e:
            self.io.err("sh: 1: %s\n" % e)
            return 2, ""
        return sub.status, out
    def getline(self, var, src):
        if src is not None:
            name = text(self.ev(src))
            if name not in self.inputs:
                try:
                    self.inputs[name] = self.sh.slurp(self.sh.path(name)).splitlines() if name != "-" else self.io.inp.read().splitlines()
                except (OSError, UnicodeDecodeError):
                    return -1
            rows = self.inputs[name]
            if not rows:
                return 0
            line = rows.pop(0)
        else:
            line = self.following()
            if line is None:
                return 0
            self.g["NR"], self.g["FNR"] = num(self.g["NR"]) + 1, num(self.g["FNR"]) + 1
        if var is None:
            self.record(line)
        else:
            self.store(var, line)
        return 1
    def following(self):
        if self.records is None:
            return None
        try:
            return next(self.records)
        except StopIteration:
            self.records = None
            return None
    def format(self, args):
        if not args:
            return ""
        fmt, rest, out, i, k = text(args[0]), args[1:], "", 0, 0
        while i < len(fmt):
            c = fmt[i]
            if c != "%":
                out += c
                i += 1
                continue
            m = re.match(r"%([-+ #0]*)(\*|\d+)?(?:\.(\*|\d+))?([a-zA-Z%])", fmt[i:])
            if not m:
                out += c
                i += 1
                continue
            i += len(m.group(0))
            flags, width, prec, conv = m.group(1), m.group(2), m.group(3), m.group(4)
            if conv == "%":
                out += "%"
                continue
            if width == "*":
                width, k = str(int(num(rest[k]))) if k < len(rest) else "", k + 1
            if prec == "*":
                prec, k = str(int(num(rest[k]))) if k < len(rest) else "", k + 1
            v = rest[k] if k < len(rest) else ""
            k += 1
            spec = "%" + flags + (width or "") + ("." + prec if prec is not None else "")
            if conv in "di":
                out += (spec + "d") % int(num(v))
            elif conv in "ouxX":
                out += (spec + ("d" if conv == "u" else conv)) % int(num(v))
            elif conv in "eEfFgG":
                out += (spec + conv) % float(num(v))
            elif conv == "c":
                out += (spec + "s") % (chr(int(v)) if not isinstance(v, str) else v[:1])
            else:
                out += (spec + "s") % text(v)
        return out
)py" R"py(    def call(self, name, args):
        if name in self.funcs:
            params, body = self.funcs[name]
            frame = {}
            for k, p in enumerate(params):
                if k < len(args):
                    a = args[k]
                    d = self.where(a[1]).get(a[1]) if a[0] == "var" else None
                    if a[0] == "var" and not isinstance(d, dict) and d is None:  # a name that is nothing yet may become an array in the function
                        d = self.where(a[1])[a[1]] = {}
                        frame[p] = d
                        frame["\x00" + p] = (self.where(a[1]), a[1])
                    else:
                        frame[p] = d if isinstance(d, dict) else self.ev(a)
                else:
                    frame[p] = ""
            if len(self.frames) > 200:
                raise Failed("awk: function %s calls itself too deep" % name, 2)
            self.frames.append(frame)
            try:
                self.ex(body)
                value = ""
            except _Return as r:
                value = r.value
            finally:
                self.frames.pop()
                for p in params:
                    link = frame.get("\x00" + p)
                    if link is not None and link[0].get(link[1]) == {} and not isinstance(frame[p], dict):
                        del link[0][link[1]]
                    elif link is not None and not isinstance(frame[p], dict):
                        pass
            return value
        if name not in _FUNCS:
            raise Failed("awk: calling undefined function %s" % name, 2)
        if name in ("sub", "gsub"):
            rx = self.regex(args[0][1] if args[0][0] == "re" else text(self.ev(args[0])))
            rep = text(self.ev(args[1]))
            target = args[2] if len(args) > 2 else ("field", ("num", 0))
            s, count, out, pos = text(self.load(target)), 0, "", 0
            for m in rx.finditer(s):
                if count and name == "sub":
                    break
                if m.end() == m.start() and count and m.start() == pos:  # nothing, directly behind what was just replaced, is no match
                    continue
                piece, j = "", 0
                while j < len(rep):
                    if rep[j] == "\\" and j + 1 < len(rep) and rep[j + 1] in "&\\":
                        piece += rep[j + 1]
                        j += 1
                    elif rep[j] == "&":
                        piece += m.group(0)
                    else:
                        piece += rep[j]
                    j += 1
                out += s[pos:m.start()] + piece
                pos = m.end()
                count += 1
            if count:
                self.store(target, out + s[pos:])
            return count
        if name == "split":
            s = text(self.ev(args[0]))
            if len(args) < 2 or args[1][0] != "var":
                raise Failed("awk: split needs an array", 2)
            parts = self.split(s, (args[2][1] if args[2][0] == "re" else text(self.ev(args[2]))) if len(args) > 2 else None) if not (len(args) > 2 and args[2][0] == "re") else self.regex(args[2][1]).split(s)
            a = self.array(args[1][1])
            a.clear()
            for k, p in enumerate(parts):
                a[str(k + 1)] = p
            return len(parts)
        if name == "match":
            s = text(self.ev(args[0]))
            m = self.regex(args[1][1] if args[1][0] == "re" else text(self.ev(args[1]))).search(s)
            self.g["RSTART"], self.g["RLENGTH"] = (m.start() + 1, m.end() - m.start()) if m else (0, -1)
            return self.g["RSTART"]
        if name == "length":
            if args and args[0][0] == "var" and isinstance(self.where(args[0][1]).get(args[0][1]), dict):
                return len(self.where(args[0][1])[args[0][1]])
            return len(text(self.ev(args[0]))) if args else len(self.fields[0])
        v = [self.ev(a) for a in args]
        if name == "substr":
            s, m = text(v[0]), num(v[1]) if len(v) > 1 else 1
            m = int(m + 0.5) if m >= 0 else -int(-m + 0.5)
            n = len(s) if len(v) < 3 else int(num(v[2]) + 0.5)
            a, b = max(m, 1), min(m + n, len(s) + 1) if len(v) > 2 else len(s) + 1
            return s[a - 1:b - 1] if b > a else ""
        if name == "index":
            return text(v[0]).find(text(v[1])) + 1
        if name == "sprintf":
            return self.format(v)
        if name == "toupper":
            return text(v[0]).upper()
        if name == "tolower":
            return text(v[0]).lower()
        if name == "int":
            return int(num(v[0]))
        if name == "sqrt":
            return self.real(math.sqrt(num(v[0])) if num(v[0]) >= 0 else float("nan"))
        if name == "sin" or name == "cos" or name == "exp":
            return getattr(math, name)(num(v[0]))
        if name == "log":
            return math.log(num(v[0])) if num(v[0]) > 0 else float("nan") if num(v[0]) < 0 else float("-inf")
        if name == "atan2":
            return math.atan2(num(v[0]), num(v[1]))
        if name == "rand":
            return random.random()
        if name == "srand":
            random.seed(int(num(v[0])) if v else int(_linux.now() * 1000))
            return 0
        if name == "system":
            self.flush()
            status, out = self.shell(text(v[0]))
            self.out.append(out)
            return status
        if name == "close":
            return self.close(text(v[0]))
        return 0
    def real(self, r):
        return int(r) if r == int(r) and abs(r) < 1e15 else r
    def flush(self):
        pass
    def close(self, name):
        if name in self.files:
            self.files.pop(name).close()
            return 0
        if name in self.pipes:
            status, out = self.shell(name, "".join(self.pipes.pop(name)))
            self.out.append(out)
            return status
        if name in self.inputs:
            del self.inputs[name]
            return 0
        return -1
    # ---- statements
    def ex(self, s):
        k = s[0]
        if k == "block":
            for x in s[1]:
                self.ex(x)
        elif k == "expr":
            self.ev(s[1])
        elif k == "print" or k == "printf":
            if k == "print":
                out = (text(self.g["OFS"]).join([self.shown(self.ev(a)) for a in s[1]]) if s[1] else self.fields[0]) + text(self.g["ORS"])
            else:
                out = self.format([self.ev(a) for a in s[1]])
            if s[2] is None:
                self.out.append(out)
            else:
                name = text(self.ev(s[3]))
                if s[2] == "|":
                    self.pipes[name] = self.pipes.get(name, []) + [out]
                elif name == "/dev/stderr":
                    self.io.err(out)
                elif name == "/dev/stdout":
                    self.out.append(out)
                else:
                    if name not in self.files:
                        try:
                            self.files[name] = open(self.sh.path(name), "a" if s[2] == ">>" else "w")
                        except OSError as e:
                            raise Failed("awk: can't redirect to %s: %s" % (name, why(e)), 2)
                    self.files[name].write(out)
        elif k == "if":
            if truth(self.ev(s[1])):
                self.ex(s[2])
            elif s[3] is not None:
                self.ex(s[3])
        elif k == "while":
            while truth(self.ev(s[1])):
                try:
                    self.ex(s[2])
                except _Break:
                    break
                except _Continue:
                    pass
        elif k == "do":
            while True:
                try:
                    self.ex(s[1])
                except _Break:
                    break
                except _Continue:
                    pass
                if not truth(self.ev(s[2])):
                    break
        elif k == "for":
            if s[1] is not None:
                self.ex(s[1])
            while s[2] is None or truth(self.ev(s[2])):
                try:
                    self.ex(s[4])
                except _Break:
                    break
                except _Continue:
                    pass
                if s[3] is not None:
                    self.ex(s[3])
        elif k == "forin":
            for key in list(self.array(s[2]).keys()):
                self.where(s[1])[s[1]] = key
                try:
                    self.ex(s[3])
                except _Break:
                    break
                except _Continue:
                    pass
        elif k == "next":
            raise _Next()
        elif k == "break":
            raise _Break()
        elif k == "continue":
            raise _Continue()
        elif k == "exit":
            raise _Exit(int(num(self.ev(s[1]))) if s[1] is not None else None)
        elif k == "return":
            raise _Return(self.ev(s[1]) if s[1] is not None else "")
        elif k == "delete":
            a = self.array(s[1])
            if s[2] is None:
                a.clear()
            else:
                a.pop(self.key(s[2]), None)
)py" R"py(    def shown(self, v):
        return v if isinstance(v, str) else text(v)
    def fits(self, k, pat):
        if pat is None:
            return True
        if pat[0] == "expr":
            return truth(self.ev(pat[1]))
        if pat[0] == "range":
            if not self.ranges.get(k):
                if not truth(self.ev(pat[1])):
                    return False
                self.ranges[k] = True
            if truth(self.ev(pat[2])):
                self.ranges[k] = False
            return True
        return False
    def run(self, operands):  # gives out what it writes, piece by piece; ends with its status
        code = 0
        try:
            try:
                for pat, body in self.rules:
                    if pat == ("BEGIN",):
                        self.ex(body)
                yield "".join(self.out)
                self.out = []
                if [1 for pat, body in self.rules if pat not in (("BEGIN",),)]:
                    self.records = self.reader(operands)
                    while True:
                        line = self.following()
                        if line is None:
                            break
                        self.g["NR"], self.g["FNR"] = num(self.g["NR"]) + 1, num(self.g["FNR"]) + 1
                        self.record(line)
                        try:
                            for k, (pat, body) in enumerate(self.rules):
                                if pat in (("BEGIN",), ("END",)) or not self.fits(k, pat):
                                    continue
                                if body is None:
                                    self.out.append(self.fields[0] + text(self.g["ORS"]))
                                else:
                                    self.ex(body)
                        except _Next:
                            pass
                        if self.out:
                            yield "".join(self.out)
                            self.out = []
            except _Exit as e:
                code = e.code if e.code is not None else code
            try:
                for pat, body in self.rules:
                    if pat == ("END",):
                        self.ex(body)
            except _Exit as e:
                code = e.code if e.code is not None else code
        finally:
            for f in self.files.values():
                f.close()
            self.files = {}
        for name in list(self.pipes):
            self.close(name)
        yield "".join(self.out)
        self.out = []
        return code
    def reader(self, operands):  # the records of all that it is to read
        files = [o for o in operands if not re.match(r"[A-Za-z_]\w*=", o)]
        for o in (operands if files else operands + ["-"]):
            m = re.match(r"([A-Za-z_]\w*)=(.*)", o)
            if m:
                self.g[m.group(1)] = _bashx.unescape(m.group(2))[0] if "\\" in m.group(2) else m.group(2)
                continue
            self.g["FILENAME"], self.g["FNR"] = ("" if o == "-" else o), 0
            rs = text(self.g["RS"])
            if o == "-" and rs == "\n":
                for l in self.io.inp.lines():
                    yield l[:-1] if l.endswith("\n") else l
                continue
            try:
                data = self.io.inp.read() if o == "-" else self.sh.slurp(self.sh.path(o))
            except (OSError, UnicodeDecodeError) as e:
                self.io.err("awk: cannot open %s (No such file or directory)\n" % o)
                self.bad = True
                continue
            if rs == "\n":
                rows = data.split("\n")
                rows = rows[:-1] if rows and rows[-1] == "" else rows
            elif rs == "":
                rows = [r for r in re.split(r"\n\n+", data.strip("\n")) if r != ""]
            else:
                rows = data.split(rs[0]) if len(rs) == 1 else self.regex(rs).split(data)
                rows = rows[:-1] if rows and rows[-1] in ("", "\n") else rows
            for r in rows:
                yield r
def t_awk(sh, argv, io):
    args, sets, progs = argv[1:], [], []
    while args and args[0].startswith("-") and args[0] != "-":
        a = args.pop(0)
        if a == "--":
            break
        if a == "-F":
            sets.append(("FS", args.pop(0) if args else " "))
        elif a.startswith("-F"):
            sets.append(("FS", a[2:]))
        elif a == "-v" and args:
            kv = args.pop(0)
            sets.append(tuple(kv.split("=", 1)) if "=" in kv else (kv, ""))
        elif a.startswith("-v") and "=" in a:
            sets.append(tuple(a[2:].split("=", 1)))
        elif a == "-f" and args:
            try:
                progs.append(sh.slurp(sh.path(args.pop(0))))
            except OSError as e:
                io.err("awk: can't open file %s\n" % a)
                return 2
        elif a in ("--version", "-V", "-version"):
            yield "mawk 1.3.4 20250131  (the lab's own awk answers to this name)\n"
            return 0
        else:
            io.err("awk: not an option: %s\n" % a)
            return 2
    if not progs:
        if not args:
            io.err("usage: awk [-F value] [-v var=value] [--] 'program text' [file ...]\nusage: awk [-F value] [-v var=value] [-f program-file] [--] [file ...]\n")
            return 2
        progs.append(args.pop(0))
    p = None
    try:
        p = Parser(lex("\n".join(progs)))
        rules = p.program()
    except Wrong as e:
        io.err("awk: line %d: %s\n" % (1 + len([1 for tok in p.t[:p.i] if tok[0] == "nl"]) if p is not None else 1, e))
        return 2
    awk = Awk(sh, io, rules, p.funcs)
    awk.g["ARGC"], awk.g["ARGV"] = len(args) + 1, dict([(str(k), v) for k, v in enumerate(["awk"] + args)])
    for k, v in sets:
        v = _bashx.unescape(v)[0] if "\\" in v else v
        awk.g[k] = "\t" if k == "FS" and v == "t" else v
    awk.bad = False
    try:
        status = yield from awk.run(args)
    except Failed as e:
        io.err(e.text + "\n")
        return e.status
    except RecursionError:
        io.err("awk: (this program is nested too deep for the lab's awk)\n")
        return 2
    return status or (2 if awk.bad else 0)
TABLE = {"awk": t_awk, "mawk": t_awk, "gawk": t_awk, "nawk": t_awk}
)py", nullptr},
    {"_toole", kPi, R"py(
import os, re, _linux
import _bashx
from _bashx import Failed, why
# sed: it changes a text line by line, as its script says.
_CLASSES = {"alpha": "a-zA-Z", "digit": "0-9", "alnum": "a-zA-Z0-9", "upper": "A-Z", "lower": "a-z", "space": " \\t\\n\\r\\f\\v", "blank": " \\t", "punct": "!-/:-@\\[-`{-~", "xdigit": "0-9A-Fa-f"}
def classes(rx):  # [[:alpha:]] as re has it
    return re.sub(r"\[:(\w+):\]", lambda m: _CLASSES.get(m.group(1), ""), rx) if "[:" in rx else rx
def _bre(rx):  # a basic expression as re has it: \( \) \{ \} \+ \? \| mean what ( ) { } + ? | mean there
    out, i = "", 0
    while i < len(rx):
        c = rx[i]
        if c == "\\" and i + 1 < len(rx):
            n = rx[i + 1]
            out += n if n in "(){}+?|" else "\\" + n
            i += 2
        elif c in "(){}+?|":
            out += "\\" + c
            i += 1
        elif c == "[":
            j = rx.find("]", i + 2)
            j = len(rx) - 1 if j < 0 else j
            while rx[i:j + 1].count("[:") > rx[i:j + 1].count(":]") and rx.find("]", j + 1) > 0:
                j = rx.find("]", j + 1)
            out += rx[i:j + 1]
            i = j + 1
        elif c == "*" and (i == 0 or out.endswith("(") and not out.endswith("\\(")):
            out += "\\*"
            i += 1
        else:
            out += c
            i += 1
    return out
class Sed:
    def __init__(self, ere, quiet):
        self.ere, self.quiet, self.last, self.made = ere, quiet, None, 0
    def one(self, a1, a2, neg, c, arg):
        self.made += 1
        return (a1, a2, neg, c, arg, self.made)
    def compile(self, rx, flags=0):
        if rx == "":
            if self.last is None:
                raise Failed("sed: -e expression #1, char 0: no previous regular expression", 1)
            return self.last
        try:
            self.last = re.compile(classes(rx if self.ere else _bre(rx)), flags)
        except re.error as e:
            raise Failed("sed: -e expression #1: Invalid regular expression: %s" % rx, 1)
        return self.last
    def until(self, s, i, d, rx=False):  # the text up to the next d that no backslash stands before: (text, where it goes on)
        out = ""
        while i < len(s) and s[i] != d:
            if rx and s[i] == "[":  # (in a pattern, what stands in [ ] is meant as it is: also a d)
                j = i + 1 + (s[i + 1:i + 2] == "^")
                j += s[j:j + 1] == "]"
                while j < len(s) and s[j] != "]":
                    j = s.find(":]", j) + 2 if s[j:j + 2] == "[:" and s.find(":]", j) > 0 else j + 1
                j = j if j < len(s) else i
                out += s[i:j + 1]
                i = j + 1
            elif s[i] == "\\" and i + 1 < len(s):
                out += s[i + 1] if s[i + 1] == d and d != "\n" else "\n" if s[i + 1] == "n" and d != "/" and False else s[i:i + 2]
                i += 2
            else:
                out += s[i]
                i += 1
        if i >= len(s):
            raise Failed("sed: -e expression #1, char %d: unterminated `s' command" % len(s), 1)
        return out, i + 1
    def address(self, s, i):
        if i < len(s) and s[i].isdigit():
            j = i
            while j < len(s) and s[j].isdigit():
                j += 1
            if j < len(s) and s[j] == "~":
                k = j + 1
                while k < len(s) and s[k].isdigit():
                    k += 1
                return ("step", int(s[i:j]), int(s[j + 1:k] or 0)), k
            return ("line", int(s[i:j])), j
        if i < len(s) and s[i] == "$":
            return ("last",), i + 1
        if i < len(s) and (s[i] == "/" or (s[i] == "\\" and i + 1 < len(s))):
            d = "/" if s[i] == "/" else s[i + 1]
            rx, j = self.until(s, i + (1 if s[i] == "/" else 2), d, True)
            flags = 0
            if j < len(s) and s[j] == "I":
                flags, j = re.I, j + 1
            return ("re", self.compile(rx, flags)), j
        return None, i
    def parse(self, s, i=0, inner=False):  # [(address 1, address 2, not?, command, its arguments)]
        out = []
        while i < len(s):
            while i < len(s) and s[i] in " \t\n;":
                i += 1
            if i >= len(s):
                break
            if s[i] == "}":
                if not inner:
                    raise Failed("sed: -e expression #1, char %d: unexpected `}'" % (i + 1), 1)
                return out, i + 1
            if s[i] == "#":
                while i < len(s) and s[i] != "\n":
                    i += 1
                continue
            a1, i = self.address(s, i)
            a2 = None
            while i < len(s) and s[i] in " \t":
                i += 1
            if a1 is not None and i < len(s) and s[i] == ",":
                i += 1
                while i < len(s) and s[i] in " \t":
                    i += 1
                if i < len(s) and s[i] == "+":
                    j = i + 1
                    while j < len(s) and s[j].isdigit():
                        j += 1
                    a2, i = ("more", int(s[i + 1:j] or 0)), j
                else:
                    a2, i = self.address(s, i)
                    if a2 is None:
                        raise Failed("sed: -e expression #1, char %d: unexpected `,'" % i, 1)
            while i < len(s) and s[i] in " \t":
                i += 1
            neg = False
            while i < len(s) and s[i] in "! \t":
                neg = neg or s[i] == "!"
                i += 1
            if i >= len(s):
                raise Failed("sed: -e expression #1, char %d: missing command" % i, 1)
            c = s[i]
            i += 1
            if c == "{":
                body, i = self.parse(s, i, True)
                out.append(self.one(a1, a2, neg, "{", body))
            elif c == "s":
                if i >= len(s):
                    raise Failed("sed: -e expression #1, char %d: unterminated `s' command" % i, 1)
                d = s[i]
                rx, i = self.until(s, i + 1, d, True)
                rep, i = self.until(s, i, d)
                flags, nth, show, glob, write = 0, 0, False, False, None
                while i < len(s) and s[i] not in ";\n}":
                    f = s[i]
                    if f == "g":
                        glob = True
                    elif f == "p":
                        show = True
                    elif f in "iI":
                        flags |= re.I
                    elif f.isdigit():
                        j = i
                        while j < len(s) and s[j].isdigit():
                            j += 1
                        nth, i = int(s[i:j]), j - 1
                    elif f == "w":
                        j = s.find("\n", i)
                        j = len(s) if j < 0 else j
                        write, i = s[i + 1:j].strip(), j - 1
                    elif f not in " \t":
                        raise Failed("sed: -e expression #1, char %d: unknown option to `s'" % (i + 1), 1)
                    i += 1
                out.append(self.one(a1, a2, neg, "s", (self.compile(rx, flags), rep, glob, nth, show, write)))
            elif c == "y":
                d = s[i]
                a, i = self.until(s, i + 1, d)
                b, i = self.until(s, i, d)
                a, b = a.replace("\\n", "\n").replace("\\\\", "\\"), b.replace("\\n", "\n").replace("\\\\", "\\")
                if len(a) != len(b):
                    raise Failed("sed: -e expression #1, char %d: strings for `y' command are different lengths" % i, 1)
                out.append(self.one(a1, a2, neg, "y", (a, b)))
            elif c in "aic":
                while i < len(s) and s[i] in " \t":
                    i += 1
                if i < len(s) and s[i] == "\\":
                    i += 1
                    if i < len(s) and s[i] == "\n":
                        i += 1
                t = ""
                while i < len(s) and s[i] != "\n":
                    if s[i] == "\\" and i + 1 < len(s):
                        t += "\n" if s[i + 1] == "\n" else s[i + 1]
                        i += 2
                    else:
                        t += s[i]
                        i += 1
                out.append(self.one(a1, a2, neg, c, t))
            elif c in "rw":
                j = s.find("\n", i)
                j = len(s) if j < 0 else j
                out.append(self.one(a1, a2, neg, c, s[i:j].strip()))
                i = j
            elif c in "bt:":
                j = i
                while j < len(s) and s[j] not in ";\n}":
                    j += 1
                out.append(self.one(a1, a2, neg, c, s[i:j].strip()))
                i = j
            elif c in "qQ":
                j = i
                while j < len(s) and s[j] in " \t0123456789":
                    j += 1
                out.append(self.one(a1, a2, neg, c, int(s[i:j].strip() or 0)))
                i = j
            elif c in "pdDnNhHgGxP=l":
                out.append(self.one(a1, a2, neg, c, None))
            else:
                raise Failed("sed: -e expression #1, char %d: unknown command: `%s'" % (i, c), 1)
        if inner:
            raise Failed("sed: -e expression #1, char %d: unmatched `{'" % len(s), 1)
        return out, i
)py" R"py(def _replace(m, rep):
    out, i = "", 0
    while i < len(rep):
        c = rep[i]
        if c == "\\" and i + 1 < len(rep):
            n = rep[i + 1]
            out += (m.group(int(n)) or "") if n.isdigit() and int(n) <= (m.lastindex or 0) else "" if n.isdigit() else "\n" if n == "n" else "\t" if n == "t" else n
            i += 2
        elif c == "&":
            out += m.group(0)
            i += 1
        else:
            out += c
            i += 1
    return out
class _Quit(Exception):
    def __init__(self, code, show):
        self.code, self.show = code, show
def t_sed(sh, argv, io):
    args, scripts, quiet, ere, inplace, files = argv[1:], [], False, False, None, []
    while args:
        a = args.pop(0)
        if a == "--":
            files += args
            break
        if a in ("-n", "--quiet", "--silent"):
            quiet = True
        elif a in ("-E", "-r", "--regexp-extended"):
            ere = True
        elif a == "-e" and args:
            scripts.append(args.pop(0))
        elif a.startswith("--expression="):
            scripts.append(a[13:])
        elif a == "-f" and args:
            try:
                scripts.append(sh.slurp(sh.path(args.pop(0))))
            except OSError as e:
                io.err("sed: couldn't open file: %s\n" % why(e))
                return 1
        elif a == "-i" or a == "--in-place" or (a.startswith("-i") and not a.startswith("-in")):
            inplace = a[2:] if a.startswith("-i") else ""
        elif a.startswith("--in-place="):
            inplace = a[11:]
        elif a in ("-s", "--separate", "-u", "--unbuffered", "-z", "--posix"):
            pass
        elif a == "--version":
            yield "sed (GNU sed) 4.9  (the lab's own sed answers to this name)\n"
            return 0
        elif a.startswith("-") and len(a) > 1 and all([c in "nErsu" for c in a[1:]]):
            quiet, ere = quiet or "n" in a, ere or "E" in a or "r" in a
        elif a.startswith("-") and len(a) > 1:
            io.err("sed: invalid option -- '%s'\nUsage: sed [OPTION]... {script-only-if-no-other-script} [input-file]...\n" % a[1:2])
            return 1
        else:
            files.append(a)
    if not scripts:
        if not files:
            io.err("Usage: sed [OPTION]... {script-only-if-no-other-script} [input-file]...\n")
            return 1
        scripts.append(files.pop(0))
    sed = Sed(ere, quiet)
    try:
        cmds, _ = sed.parse("\n".join(scripts))
    except Failed as e:
        io.err(e.text + "\n")
        return e.status
    labels = {}
    def index(cs, path):
        for k, c in enumerate(cs):
            if c[3] == ":":
                labels[c[4]] = path + [k]
            elif c[3] == "{":
                index(c[4], path + [k])
    index(cmds, [])
    status = 0
    def work(rows, name):  # all lines of one input: what it gives out, as a list of pieces
        out, hold, state, k = [], "", {}, 0
        def fits(addr, line, num_):
            return (addr[0] == "line" and num_ == addr[1]) or (addr[0] == "last" and num_ == len(rows)) or (addr[0] == "re" and addr[1].search(line) is not None) or (
                addr[0] == "step" and (num_ >= addr[1] and (num_ - addr[1]) % addr[2] == 0 if addr[2] > 0 else num_ == addr[1]))
        def chosen(c, line, num_):
            a1, a2, neg = c[0], c[1], c[2]
            if a1 is None:
                hit = True
            elif a2 is None:
                hit = fits(a1, line, num_)
            else:
                key = c[5]
                if key in state:
                    end = state[key]
                    hit = True
                    if (isinstance(end, int) and num_ >= end) or (not isinstance(end, int) and (fits(a2, line, num_) if a2[0] != "line" else num_ >= a2[1])):
                        del state[key]
                elif fits(a1, line, num_):
                    hit = True
                    if a2[0] == "more":
                        if a2[1] > 0:
                            state[key] = num_ + a2[1]
                    elif not (a2[0] == "line" and a2[1] <= num_):
                        state[key] = a2
                else:
                    hit = False
            return hit != neg
        while k < len(rows):
            space, k, after, gone, show = rows[k], k + 1, [], False, not quiet
            try:
                todo, jumps, did = [(cmds, 0)], 0, False
                while todo:
                    cs, i = todo.pop()
                    if i >= len(cs):
                        continue
                    todo.append((cs, i + 1))
                    c = cs[i]
                    if c[3] in (":", "}") or not chosen(c, space, k):
                        continue
                    op, arg = c[3], c[4]
                    if op == "{":
                        todo.append((arg, 0))
                    elif op == "s":
                        rx, rep, glob, nth, shows, write = arg
                        count, pos, built, changed = 0, 0, "", False
                        for m in rx.finditer(space):
                            if m.end() == m.start() and changed and m.start() == pos:  # nothing, directly behind what was just replaced, is no match
                                continue
                            count += 1
                            if nth and count < nth:
                                continue
                            built += space[pos:m.start()] + _replace(m, rep)
                            pos, changed = m.end(), True
                            if not glob:
                                break
                        if changed:
                            space, did = built + space[pos:], True
                            if shows:
                                out.append(space + "\n")
                            if write:
                                try:
                                    f = open(sh.path(write), "a")
                                    f.write(space + "\n")
                                    f.close()
                                except OSError:
                                    pass
                    elif op == "y":
                        space = "".join([arg[1][arg[0].index(ch)] if ch in arg[0] else ch for ch in space])
                    elif op == "p":
                        out.append(space + "\n")
                    elif op == "P":
                        out.append(space.split("\n")[0] + "\n")
                    elif op == "d":
                        gone = True
                        break
                    elif op == "D":
                        if "\n" in space:
                            rows.insert(k, space.split("\n", 1)[1])
                        gone = True
                        break
                    elif op == "=":
                        out.append("%d\n" % k)
                    elif op == "l":
                        out.append(space.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n") + "$\n")
                    elif op == "a":
                        after.append(arg + "\n")
                    elif op == "i":
                        out.append(arg + "\n")
                    elif op == "c":
                        if c[1] is None or c[5] not in state:
                            out.append(arg + "\n")
                        gone = True
                        break
                    elif op == "r":
                        try:
                            after.append(sh.slurp(sh.path(arg)))
                        except OSError:
                            pass
                    elif op == "w":
                        try:
                            f = open(sh.path(arg), "a")
                            f.write(space + "\n")
                            f.close()
                        except OSError:
                            pass
                    elif op == "n":
                        if show:
                            out.append(space + "\n")
                        if k >= len(rows):
                            gone = True
                            break
                        space, k = rows[k], k + 1
                    elif op == "N":
                        if k >= len(rows):
                            break
                        space, k = space + "\n" + rows[k], k + 1
                    elif op == "h":
                        hold = space
                    elif op == "H":
                        hold = hold + "\n" + space
                    elif op == "g":
                        space = hold
                    elif op == "G":
                        space = space + "\n" + hold
                    elif op == "x":
                        space, hold = hold, space
                    elif op in "bt":
                        if op == "t" and not did:
                            continue
                        did = False
                        jumps += 1
                        if jumps > 10000:
                            raise Failed("sed: (this script goes round and round: the lab's sed stops it)", 1)
                        if arg == "":
                            break
                        if arg not in labels:
                            raise Failed("sed: -e expression #1: can't find label for jump to `%s'" % arg, 1)
                        path, cur, todo = labels[arg], cmds, []
                        for depth, at in enumerate(path):
                            todo.append((cur, at + 1))
                            if depth + 1 < len(path):
                                cur = cur[at][4]
                    elif op in "qQ":
                        raise _Quit(arg, op == "q")
            except _Quit as q:
                if q.show and show:
                    out.append(space + "\n")
                out.extend(after)
                return out, q.code, True
            if not gone and show:
                out.append(space + "\n")
            out.extend(after)
        return out, 0, False
)py" R"py(    def rows_of(data):
        rows = data.split("\n")
        return (rows[:-1] if rows and rows[-1] == "" else rows), data.endswith("\n") or data == ""
    try:
        if inplace is not None:
            if not files:
                io.err("sed: no input files\n")
                return 1
            for f in files:
                path = sh.path(f)
                try:
                    data = sh.slurp(path)
                except (OSError, UnicodeDecodeError) as e:
                    io.err("sed: can't read %s: %s\n" % (f, why(e)))
                    status = 2
                    continue
                rows, ended = rows_of(data)
                out, code, quit = work(rows, f)
                new = "".join(out)
                try:
                    if inplace:
                        b = open(path + inplace if "*" not in inplace else path.rsplit("/", 1)[0] + "/" + inplace.replace("*", path.rsplit("/", 1)[-1]), "w")
                        b.write(data)
                        b.close()
                    w = open(path, "w")
                    w.write(new if ended or not new.endswith("\n") else new[:-1])
                    w.close()
                except OSError as e:
                    io.err("sed: couldn't open temporary file %s: %s\n" % (f, why(e)))
                    status = 4
            return status
        data, ended = "", True
        if not files:
            data = io.inp.read()
        for f in files:
            if f == "-":
                data += io.inp.read()
                continue
            try:
                data += sh.slurp(sh.path(f))
            except (OSError, UnicodeDecodeError) as e:
                io.err("sed: can't read %s: %s\n" % (f, why(e)))
                status = 2
        rows, ended = rows_of(data)
        out, code, quit = work(rows, "-")
        new = "".join(out)
        yield new if ended or not new.endswith("\n") else new[:-1]
        return code or status
    except Failed as e:
        io.err(e.text + "\n")
        return e.status
TABLE = {"sed": t_sed}
)py", nullptr},
};

}  // namespace

const std::vector<Book>& toolBooks() { return kBooks; }

}  // namespace ckt
