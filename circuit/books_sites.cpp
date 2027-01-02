// =============================================================================
//  circuit/books_sites.cpp  -  web sites in a Raspberry Pi's Python: Flask, and Jinja2 for the pages
// =============================================================================
//  A program's routes, templates, forms, cookies and streams work as in Flask 3; the pages
//  are made by a small Jinja2, which knows its statements, filters and tests, inheritance
//  and macros. The server speaks HTTP over the simulated network.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi    = Book::Pi;
const std::vector<Book> kBooks = {
    {"markupsafe", kPi, R"py(
def _safe(s):
    return s.replace("&", "&amp;").replace(">", "&gt;").replace("<", "&lt;").replace("'", "&#39;").replace('"', "&#34;")
class Markup:  # text that is HTML already
    def __init__(self, s=""):
        self._s = s.__html__() if hasattr(s, "__html__") else str(s)
    def __html__(self): return self._s
    def __str__(self): return self._s
    def __repr__(self): return "Markup(%r)" % self._s
    def __len__(self): return len(self._s)
    def __bool__(self): return bool(self._s)
    def __eq__(self, b): return self._s == (b._s if isinstance(b, Markup) else b)
    def __hash__(self): return hash(self._s)
    def __contains__(self, x): return str(x) in self._s
    def __iter__(self): return iter(self._s)
    def __getitem__(self, i): return Markup(self._s[i])
    def __add__(self, b): return Markup(self._s + escape(b)._s)
    def __radd__(self, b): return Markup(escape(b)._s + self._s)
    def __mul__(self, n): return Markup(self._s * n)
    def __mod__(self, b):
        def one(x): return x if isinstance(x, (int, float)) else escape(x)._s
        return Markup(self._s % (tuple([one(x) for x in b]) if isinstance(b, tuple) else {k: one(v) for k, v in b.items()} if isinstance(b, dict) else one(b)))
    def format(self, *args, **named): return Markup(self._s.format(*[escape(x)._s for x in args], **{k: escape(v)._s for k, v in named.items()}))
    def join(self, all): return Markup(self._s.join([escape(x)._s for x in all]))
    def unescape(self):
        import html
        return html.unescape(self._s)
    def striptags(self):
        import re
        import html
        return html.unescape(" ".join(re.sub("<[^>]*>", "", re.sub("(?s)<!--.*?-->", "", self._s)).split()))
    @classmethod
    def escape(cls, s): return escape(s)
    def __getattr__(self, name):  # as a text has it
        if name[:2] == "__": raise AttributeError(name)
        f = getattr(self._s, name)
        def do(*args):
            r = f(*[x._s if isinstance(x, Markup) else x for x in args])
            return Markup(r) if isinstance(r, str) else [Markup(x) for x in r] if isinstance(r, list) else r
        return do
def escape(s): return Markup(s) if hasattr(s, "__html__") else Markup(_safe(str(s)))
def escape_silent(s): return Markup() if s is None else escape(s)
def soft_str(s): return s if isinstance(s, (str, Markup)) else str(s)
)py", nullptr},
    {"jinja2", kPi, R"py(
import os, re, _core
from markupsafe import Markup, escape
from collections import namedtuple
__version__ = "3.1.6"
class TemplateError(Exception):
    @property
    def message(self): return self.args[0] if self.args else None
class TemplateNotFound(TemplateError):
    def __init__(self, name, message=None):
        super().__init__(message or name)
        self.name, self.templates = name, [name]
class TemplateSyntaxError(TemplateError):
    def __init__(self, message, lineno, name=None, filename=None):
        super().__init__(message)
        self.lineno, self.name, self.filename = lineno, name, filename
class TemplateAssertionError(TemplateSyntaxError): pass
class TemplateRuntimeError(TemplateError): pass
class UndefinedError(TemplateRuntimeError): pass
class Undefined:
    def __init__(self, hint): self._hint = hint
    def _fail(self, *args): raise UndefinedError(self._hint)
    def __getattr__(self, name):
        if name[:2] == "__" or name == "_waits": raise AttributeError(name)
        raise UndefinedError(self._hint)
    __add__ = __radd__ = __sub__ = __rsub__ = __mul__ = __rmul__ = __truediv__ = __rtruediv__ = __floordiv__ = __mod__ = __pow__ = __neg__ = __call__ = __getitem__ = __lt__ = __le__ = __gt__ = __ge__ = __int__ = __float__ = _fail
    def __str__(self): return ""
    def __repr__(self): return "Undefined"
    def __len__(self): return 0
    def __iter__(self): return iter(())
    def __bool__(self): return False
    def __eq__(self, b): return isinstance(b, Undefined)
    def __ne__(self, b): return not isinstance(b, Undefined)
    def __hash__(self): return 7
class StrictUndefined(Undefined):
    def __str__(self): self._fail()
    def __bool__(self): self._fail()
    def __iter__(self): self._fail()
    def __len__(self): self._fail()
ChainableUndefined = DebugUndefined = Undefined

# ---- The text of an expression in pieces
_piece = re.compile(r"\s*(?:(\d+\.\d+(?:[eE][+-]?\d+)?|\d+)|([A-Za-z_]\w*)|(\"(?:[^\"\\]|\\.)*\"|'(?:[^'\\]|\\.)*')|(==|!=|<=|>=|//|\*\*|[-+*/%~|.,:()\[\]{}<>=]))", re.S)
def _cut(s, line):
    out, i, n = [], 0, len(s)
    while i < n:
        m = _piece.match(s, i)
        if not m:
            if not s[i:].strip(): break
            raise TemplateSyntaxError("unexpected char %r at %d" % (s[i:].strip()[0], i), line)
        num, name, text, op = m.groups()
        out.append(("n", float(num) if "." in num or "e" in num else int(num)) if num else ("w", name) if name else ("s", _plain(text[1:-1])) if text else ("o", op))
        i = m.end()
    return out + [("e", "")]
def _plain(s):
    if "\\" not in s: return s
    return re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t", "r": "\r"}.get(m.group(1), m.group(1)), s)
# Expressions become functions of the names that there are
class _Reader:
    def __init__(self, env, s, line): self.env, self.all, self.i, self.line = env, _cut(s, line), 0, line
    def wrong(self, words): raise (TemplateAssertionError if words[:3] == "No " else TemplateSyntaxError)(words, self.line)
    def at(self, *ops):
        k, v = self.all[self.i]
        return k in ("o", "w") and v in ops
    def take(self, *ops):
        if self.at(*ops):
            self.i += 1
            return self.all[self.i - 1][1]
    def need(self, op):
        if not self.take(op): self.wrong("expected token %r, got %r" % (op, self.all[self.i][1] or "end of print statement"))
    def name(self):
        k, v = self.all[self.i]
        if k != "w": self.wrong("expected token 'name', got %r" % v)
        self.i += 1
        return v
    def end(self):
        if self.all[self.i][0] != "e": self.wrong("expected token 'end of statement block', got %r" % self.all[self.i][1])
    def tuple(self, short=False):  # short: without "a if b"
        a = self.expr(short)
        if not self.at(","): return a
        all = [a]
        while self.take(","):
            if self.all[self.i][0] == "e" or self.at(")", "in", "if"): break
            all.append(self.expr(short))
        return lambda c: tuple([f(c) for f in all])
    def expr(self, short=False):
        a = self.either()
        while not short and self.take("if"):
            cond, line = self.either(), self.line
            b = self.expr() if self.take("else") else lambda c: Undefined("the inline if-expression on line %d evaluated to false and no else section was defined." % line)
            a = self._choice(cond, a, b)
        return a
    def _choice(self, cond, a, b): return lambda c: a(c) if cond(c) else b(c)
    def either(self):
        a = self.both()
        while self.take("or"): a = self._or(a, self.both())
        return a
    def _or(self, a, b): return lambda c: a(c) or b(c)
    def both(self):
        a = self.opposite()
        while self.take("and"): a = self._and(a, self.opposite())
        return a
    def _and(self, a, b): return lambda c: a(c) and b(c)
    def opposite(self):
        if self.take("not"):
            a = self.opposite()
            return lambda c: not a(c)
        return self.compared()
    def compared(self):
        a, steps = self.sum(), []
        while True:
            op = self.take("==", "!=", "<=", ">=", "<", ">", "in")
            if not op and self.at("not") and self.all[self.i + 1][1] == "in": self.i, op = self.i + 2, "not in"
            if not op: break
            steps.append((_compare[op], self.sum()))
        if not steps: return a
        def run(c):
            x = a(c)
            for do, b in steps:
                y = b(c)
                if not do(x, y): return False
                x = y
            return True
        return run
    def _two(self, do, a, b): return lambda c: do(a(c), b(c))
    def sum(self):
        a = self.joined()
        while self.at("+", "-"): a = self._two(_plus if self.take("+") else (self.take("-"), _minus)[1], a, self.joined())
        return a
    def joined(self):
        a = self.product()
        if not self.at("~"): return a
        all = [a]
        while self.take("~"): all.append(self.product())
        def run(c):
            x = [f(c) for f in all]
            return Markup("").join(x) if any([isinstance(v, Markup) for v in x]) else "".join([str(v) for v in x])
        return run
    def product(self):
        a = self.signed()
        while self.at("*", "/", "//", "%"): a = self._two(_times[self.take("*", "/", "//", "%")], a, self.signed())
        return a
    def signed(self, filters=True):
        if self.at("-", "+"):
            minus, a = self.take("-"), None
            self.take("+")
            a = self.signed(False)
            a = self._minus(a) if minus else a
        else:
            a = self.thing()
            a = self.after(a)
            if self.take("**"): a = self._two(lambda x, y: x ** y, a, self.signed(False))
        return self.filters(a) if filters else a
    def _minus(self, a): return lambda c: -a(c)
    def given(self):  # what stands in brackets behind a name
        args, named = [], []
        while not self.take(")"):
            if args or named: self.need(",")
            if self.take(")"): break
            if self.take("*"): args.append((True, self.expr()))
            elif self.take("**"): named.append((None, self.expr()))
            elif self.all[self.i][0] == "w" and self.all[self.i + 1] == ("o", "="):
                k = self.name()
                self.i += 1
                named.append((k, self.expr()))
            else: args.append((False, self.expr()))
        def run(c):
            a, n = [], {}
            for star, f in args:
                if star: a.extend(f(c))
                else: a.append(f(c))
            for k, f in named:
                if k is None: n.update(f(c))
                else: n[k] = f(c)
            return a, n
        return run
    def thing(self):
        k, v = self.all[self.i]
        self.i += 1
        if k == "n": return lambda c: v
        if k == "s":
            while self.all[self.i][0] == "s":
                v += self.all[self.i][1]
                self.i += 1
            return lambda c: v
        if k == "w":
            if v in ("true", "True"): return lambda c: True
            if v in ("false", "False"): return lambda c: False
            if v in ("none", "None"): return lambda c: None
            return lambda c: c.get(v)
        if v == "(":
            if self.take(")"): return lambda c: ()
            a = self.tuple()
            self.need(")")
            return a
        if v == "[":
            all = []
            while not self.take("]"):
                if all: self.need(",")
                if self.take("]"): break
                all.append(self.expr())
            return lambda c: [f(c) for f in all]
        if v == "{":
            all = []
            while not self.take("}"):
                if all: self.need(",")
                if self.take("}"): break
                a = self.expr()
                self.need(":")
                all.append((a, self.expr()))
            return lambda c: {a(c): b(c) for a, b in all}
        self.wrong("unexpected %r" % (v or "end of template"))
    def after(self, a):
        while True:
            if self.take("."):
                k, v = self.all[self.i]
                self.i += 1
                a = self._attr(a, v)
            elif self.take("["):
                parts, colons = [None], 0
                while not self.take("]"):
                    if self.take(":"):
                        colons += 1
                        parts.append(None)
                    else: parts[-1] = self.expr()
                a = self._slice(a, parts) if colons else self._item(a, parts[0])
            elif self.take("("): a = self._call(a, self.given())
            else: return a
    def _attr(self, a, name): return lambda c: _get(a(c), name, True)
    def _item(self, a, at): return lambda c: _get(a(c), at(c), False)
    def _slice(self, a, parts):
        def run(c):
            p = [f(c) if f else None for f in parts] + [None]
            return a(c)[p[0]:p[1]] if p[2] is None else a(c)[p[0]:p[1]:p[2]]
        return run
    def _call(self, a, given):
        def run(c):
            args, named = given(c)
            return a(c)(*args, **named)
        return run
    def filters(self, a):
        while True:
            if self.take("|"):
                n = self.name()
                while self.take("."): n += "." + self.name()
                if n not in self.env.filters: self.wrong("No filter named %r." % n)
                a = self._filter(a, n, self.given() if self.take("(") else None)
            elif self.take("is"):
                no, n = self.take("not"), self.name()
                if n not in _tests and n not in self.env.tests: self.wrong("No test named %r." % n)
                b = None
                if self.take("("): b = self.given()
                elif self.all[self.i][0] in ("n", "s") or (self.all[self.i][0] == "w" and not self.at("else", "or", "and", "is", "in", "not", "if")):
                    b = self._one(self.after(self.thing()))
                a = self._test(a, n, b, no)
            elif self.at("("): a = self._call(a, (self.take("("), self.given())[1])
            else: return a
    def _one(self, f): return lambda c: ([f(c)], {})
    def _filter(self, a, n, given):
        def run(c):
            args, named = given(c) if given else ((), {})
            return self.env.filters[n](a(c), *args, **named)
        return run
    def _test(self, a, n, given, no):
        do = self.env.tests.get(n) or _tests[n]
        def run(c):
            args, named = given(c) if given else ((), {})
            return bool(do(a(c), *args)) != bool(no)
        return run
def _get(x, k, dot):
    if dot:
        try: return getattr(x, k)
        except AttributeError: pass
    try: return x[k]
    except (KeyError, IndexError, TypeError, AttributeError): pass
    if isinstance(x, Undefined): x._fail()
    if not dot and isinstance(k, str) and hasattr(x, k): return getattr(x, k)
    return Undefined("%r has no attribute %r" % (_kind(x), k) if isinstance(k, str) else "%s has no element %r" % (_kind(x), k))
def _kind(x): return "None" if x is None else type(x).__name__ + " object"
def _plus(a, b): return a + b
def _minus(a, b): return a - b
_times = {"*": lambda a, b: a * b, "/": lambda a, b: a / b, "//": lambda a, b: a // b, "%": lambda a, b: a % b}
_compare = {"==": lambda a, b: a == b, "!=": lambda a, b: a != b, "<": lambda a, b: a < b, ">": lambda a, b: a > b, "<=": lambda a, b: a <= b, ">=": lambda a, b: a >= b, "in": lambda a, b: a in b, "not in": lambda a, b: a not in b}
def _number(x): return isinstance(x, (int, float)) and not isinstance(x, bool)
def _listed(x): return hasattr(x, "__iter__") or isinstance(x, (list, tuple, dict, str, set)) or _core.kind(x) in ("generator", "range")
_tests = {"defined": lambda x: not isinstance(x, Undefined), "undefined": lambda x: isinstance(x, Undefined), "none": lambda x: x is None, "number": lambda x: isinstance(x, (int, float)), "string": lambda x: isinstance(x, (str, Markup)),
    "mapping": lambda x: isinstance(x, dict), "iterable": _listed, "sequence": lambda x: isinstance(x, (list, tuple, str, dict)), "even": lambda x: x % 2 == 0, "odd": lambda x: x % 2 == 1,
    "divisibleby": lambda x, n: x % n == 0, "true": lambda x: x is True, "false": lambda x: x is False, "boolean": lambda x: isinstance(x, bool), "integer": lambda x: isinstance(x, int) and not isinstance(x, bool),
    "float": lambda x: isinstance(x, float), "sameas": lambda x, y: x is y, "in": lambda x, y: x in y, "eq": lambda x, y: x == y, "equalto": lambda x, y: x == y, "ne": lambda x, y: x != y, "lt": lambda x, y: x < y, "lessthan": lambda x, y: x < y,
    "gt": lambda x, y: x > y, "greaterthan": lambda x, y: x > y, "le": lambda x, y: x <= y, "ge": lambda x, y: x >= y, "callable": callable, "lower": lambda x: str(x).islower(), "upper": lambda x: str(x).isupper(), "escaped": lambda x: hasattr(x, "__html__")}
def _missing(x, value="", boolean=False): return value if isinstance(x, Undefined) or (boolean and not x) else x
def _path(name, otherwise=None):
    parts = [int(p) if p.isdigit() else p for p in str(name).split(".")]
    def of(x):
        for p in parts: x = _get(x, p, isinstance(p, str))
        return otherwise if otherwise is not None and isinstance(x, Undefined) else x
    return of
def _join(all, d="", attribute=None):
    all = [_path(attribute)(x) for x in all] if attribute is not None else list(all)
    return Markup(escape(d)).join(all) if isinstance(d, Markup) or any([isinstance(x, Markup) for x in all]) else str(d).join([str(x) for x in all])
def _sort(all, reverse=False, case_sensitive=False, attribute=None):
    def key(x):
        k = [_path(a)(x) for a in str(attribute).split(",")] if attribute is not None else [x]
        return k if case_sensitive else [v.lower() if isinstance(v, str) else v for v in k]
    return sorted(all, key=key, reverse=reverse)
def _map(all, *args, attribute=None, default=None):
)py" R"py(    if attribute is not None: return [_path(attribute, default)(x) for x in all]
    return [_filters[args[0]](x, *args[1:]) for x in all]
def _pick(keep, by):
    def do(all, *args):
        of = _path(args[0]) if by else lambda x: x
        args = args[1:] if by else args
        return [x for x in all if bool(_tests[args[0]](of(x), *args[1:]) if args else of(x)) == keep]
    return do
def _json(x, indent=None):
    import json
    return Markup(json.dumps(x, indent=indent, sort_keys=True).replace("<", "\\u003c").replace(">", "\\u003e").replace("&", "\\u0026").replace("'", "\\u0027"))
def _shorten(s, length=255, killwords=False, end="...", leeway=5):
    if len(s) <= length + leeway: return s
    s = s[:length - len(end)]
    return s + end if killwords else s.rsplit(" ", 1)[0] + end
def _size(n, binary=False):
    n, base = float(n), 1024 if binary else 1000
    if n < base: return "1 Byte" if n == 1 else "%d Bytes" % n
    for p in ("Ki", "Mi", "Gi", "Ti") if binary else ("k", "M", "G", "T"):
        n /= base
        if n < base: break
    return "%.1f %sB" % (n, p)
def _round(x, precision=0, method="common"):
    import math
    if method == "common": return round(x, precision)
    return (math.ceil if method == "ceil" else math.floor)(x * 10 ** precision) / 10 ** precision
def _group(all, attribute, default=None):
    out = []
    for x in _sort(all, attribute=attribute):
        k = _path(attribute, default)(x)
        if not out or out[-1][0] != k: out.append(_Group(k, []))
        out[-1][1].append(x)
    return out
_Group = namedtuple("_Group", ["grouper", "list"])
def _batch(all, n, fill_with=None):
    all = list(all)
    for i in range(0, len(all), n): yield all[i:i + n] + ([fill_with] * (n - len(all[i:i + n])) if fill_with is not None else [])
def _once(all):
    out = []
    for x in all:
        if x not in out: out.append(x)
    return out
def _int(x, default=0, base=10):
    try: return int(x, base) if isinstance(x, str) and base != 10 else int(float(x)) if isinstance(x, str) and "." in x else int(x)
    except (ValueError, TypeError): return default
def _float(x, default=0.0):
    try: return float(x)
    except (ValueError, TypeError): return default
def _query(x):
    from urllib.parse import quote, urlencode
    return quote(str(x)) if isinstance(x, (str, int, float, Markup)) else urlencode(x)
def _indent(s, width=4, first=False, blank=False):
    pad = " " * width if type(width) is int else width
    lines = str(s).split("\n")
    out = "\n".join([lines[0]] + [pad + l if l or blank else l for l in lines[1:]])
    return pad + out if first else out
_filters = {"safe": Markup, "e": escape, "escape": escape, "forceescape": lambda x: escape(str(x)), "upper": lambda x: x.upper() if isinstance(x, Markup) else str(x).upper(), "lower": lambda x: x.lower() if isinstance(x, Markup) else str(x).lower(),
    "title": lambda s: re.sub(r"[^-\s({\[<]+", lambda m: m.group(0)[0].upper() + m.group(0)[1:].lower(), str(s)), "capitalize": lambda x: str(x).capitalize(), "trim": lambda x, chars=None: str(x).strip(chars),
    "length": len, "count": len, "default": _missing, "d": _missing, "join": _join, "replace": lambda s, a, b, count=-1: str(s).replace(a, b, count) if count is not None and count >= 0 else str(s).replace(a, b), "round": _round, "int": _int, "float": _float, "string": lambda x: x if isinstance(x, Markup) else str(x),
    "list": list, "first": lambda x: next(iter(x), Undefined("No first item, sequence was empty.")), "last": lambda x: list(x)[-1] if len(list(x)) else Undefined("No last item, sequence was empty."), "sort": _sort,
    "reverse": lambda x: x[::-1] if isinstance(x, str) else list(reversed(list(x))), "sum": lambda x, attribute=None, start=0: sum([_path(attribute)(v) for v in x] if attribute is not None else x, start), "min": lambda x, attribute=None: min(x, key=_path(attribute)) if attribute else min(x),
    "max": lambda x, attribute=None: max(x, key=_path(attribute)) if attribute else max(x), "tojson": _json, "abs": abs, "format": lambda s, *args, **named: str(s) % (named or args), "unique": _once, "map": _map, "select": _pick(True, False), "reject": _pick(False, False),
    "selectattr": _pick(True, True), "rejectattr": _pick(False, True), "truncate": _shorten, "wordcount": lambda s: len(str(s).split()), "urlencode": _query, "filesizeformat": _size, "items": lambda x: x.items() if x else [],
    "dictsort": lambda x, case_sensitive=False, by="key", reverse=False: sorted(x.items(), key=lambda p: (lambda v: v.lower() if isinstance(v, str) and not case_sensitive else v)(p[0 if by == "key" else 1]), reverse=reverse), "striptags": lambda s: Markup(str(s)).striptags(), "indent": _indent,
    "center": lambda s, width=80: str(s).center(width), "groupby": _group, "batch": _batch, "attr": lambda x, n: getattr(x, n, Undefined("no attribute")), "pprint": repr, "random": lambda x: __import_random().choice(list(x)), "wordwrap": lambda s, width=79: __import_wrap(s, width)}
def __import_random():
    import random
    return random
def __import_wrap(s, width):
    import textwrap
    return "\n".join(textwrap.wrap(str(s), width))

# ---- The names that a template sees
class _Names:
    def __init__(self, env, given, escapes): self.env, self.rooms, self.blocks, self.escapes, self.skips = env, [given, {}], {}, escapes, False
    def get(self, name):
        for i in range(len(self.rooms) - 1, -1, -1):
            if name in self.rooms[i]: return self.rooms[i][name]
        if name in self.env.globals: return self.env.globals[name]
        if name == "self": return _Self(self)
        return self.env.undefined("%r is undefined" % name)
    def text(self, nodes):
        out = []
        for f in nodes: f(self, out)
        s = "".join(out)
        return Markup(s) if self.escapes else s
class _Self:
    def __init__(self, c): self._c = c
    def __getattr__(self, name): return lambda: _block(self._c, name, 0)
def _block(c, name, level):
    all = c.blocks.get(name, [])
    if level >= len(all): return Undefined("there is no parent block called %r." % name)
    c.rooms.append({"super": lambda: _block(c, name, level + 1)})
    try: return c.text(all[level])
    finally: c.rooms.pop()
class _Loop:
    def __init__(self, all, depth, again): self._all, self.index0, self.length, self.depth, self.depth0, self._again, self._last = all, 0, len(all), depth, depth - 1, again, ()
    @property
    def index(self): return self.index0 + 1
    @property
    def first(self): return self.index0 == 0
    @property
    def last(self): return self.index0 == self.length - 1
    @property
    def revindex(self): return self.length - self.index0
    @property
    def revindex0(self): return self.length - self.index0 - 1
    @property
    def previtem(self): return self._all[self.index0 - 1] if self.index0 else Undefined("there is no previous item")
    @property
    def nextitem(self): return self._all[self.index0 + 1] if self.index0 + 1 < self.length else Undefined("there is no next item")
    def cycle(self, *args): return args[self.index0 % len(args)]
    def changed(self, *v):
        was, self._last = self._last, v
        return was != v
    def __call__(self, all): return self._again(all)
    def __len__(self): return self.length
class _Space:
    def __init__(self, *args, **named):
        for k, v in list(named.items()) + (list(args[0].items()) if args else []): setattr(self, k, v)
class _Cycler:
    def __init__(self, *items): self.items, self.pos = items, 0
    @property
    def current(self): return self.items[self.pos]
    def next(self):
        x, self.pos = self.current, (self.pos + 1) % len(self.items)
        return x
    def reset(self): self.pos = 0
class _Joiner:
    def __init__(self, sep=", "): self.sep, self.used = sep, False
    def __call__(self):
        if self.used: return self.sep
        self.used = True
        return ""
# ---- A template: every part of it is a function that adds its text to a list
_mark = re.compile(r"\{\{|\{%|\{#")
class _Maker:
    def __init__(self, env, text, escapes):
        self.env, self.escapes, self.blocks, self.parts, self.i, self._open = env, escapes, {}, self._split(text.replace("\r\n", "\n"), env), 0, []
        self.root = self.nodes()
    def _split(self, s, env):
        if s[-1:] == "\n" and not env.keep_trailing_newline: s = s[:-1]
        parts, i, strip, line = [], 0, False, 1
        while True:
            m = _mark.search(s, i)
            text = s[i:m.start()] if m else s[i:]
            line_at = line + text.count("\n")
            if strip: text = text.lstrip()
            if not m:
                if text: parts.append(("text", text, line))
                return parts
            j, what = m.end(), m.group(0)
            if s[j:j + 1] == "-": text, j = text.rstrip(), j + 1
            elif s[j:j + 1] == "+": j += 1
            elif env.lstrip_blocks and what != "{{":
                cut = text.rfind("\n") + 1
                if not text[cut:].strip() and (cut or not parts): text = text[:cut]
            if text: parts.append(("text", text, line))
            end = {"{{": "}}", "{%": "%}", "{#": "#}"}[what]
            k = self._close(s, j, end)
            if k < -1: raise TemplateSyntaxError("unexpected char %r at %d" % (s[-k], -k), line_at)
            if k < 0: raise TemplateSyntaxError("Missing end of comment tag" if what == "{#" else "unexpected end of template, expected 'end of %s'." % ("print statement" if what == "{{" else "statement block"), line_at)
            body, strip, i = s[j:k], False, k + 2
            if body[-1:] == "-": body, strip = body[:-1], True
            elif body[-1:] == "+" and what == "{%": body = body[:-1]
            elif what != "{{" and env.trim_blocks and s[i:i + 1] == "\n": i += 1
            line = line_at + s[m.start():i].count("\n")
            if what == "{%" and body.split()[:1] == ["raw"]:
                e = re.compile(r"\{%[-+]?\s*endraw\s*[-+]?%\}").search(s, i)
                if not e: raise TemplateSyntaxError("Missing end of raw directive", line_at)
                parts.append(("text", s[i:e.start()], line_at))
                i = e.end()
            elif what != "{#": parts.append(("print" if what == "{{" else "do", body.strip(), line_at))
    def _close(self, s, j, end):  # (not within a text in quotation marks)
        if end == "#}": return s.find(end, j)
        quote = depth = 0
        while j < len(s):
            c = s[j]
            if quote:
                if c == "\\": j += 1
                elif c == quote: quote = 0
            elif c in "'\"": quote, begun = c, j
            elif c == "{": depth += 1
            elif s[j:j + 2] == end and not (depth and end == "}}"): return j
            elif c == "}": depth -= 1
            j += 1
        return -begun if quote else -1
    def nodes(self, *ends):
        all = []
        while self.i < len(self.parts):
            kind, body, line = self.parts[self.i]
            if kind == "text": all.append(self._text(body))
            elif kind == "print":
                r = _Reader(self.env, body, line)
                f = r.tuple()
                if r.all[r.i][0] != "e": r.wrong("expected token 'end of print statement', got %r" % r.all[r.i][1])
                all.append(self._print(f))
            else:
                word = body.split(None, 1)[0] if body else ""
                word = re.match(r"\w*", word).group(0)
                if word in ends: return all
                make = getattr(self, "do_" + word, None)
                if not make:
                    raise TemplateSyntaxError("Encountered unknown tag %r." % word + self._wanted(ends), line)
                self.i += 1
                self._open.append(word)
                node = make(_Reader(self.env, body[len(word):], line), line)
                self._open.pop()
                if node: all.append(node)
                continue
            self.i += 1
        if ends: raise TemplateSyntaxError("Unexpected end of template." + self._wanted(ends), self.parts[-1][2] if self.parts else 1)
        return all
    def _wanted(self, ends): return " Jinja was looking for the following tags: " + " or ".join([repr(e) for e in ends]) + ". The innermost block that needs to be closed is %r." % self._open[-1] if ends else ""
    def _text(self, s): return lambda c, out: out.append(s)
    def _print(self, f):
        def run(c, out):
            v = f(c)
            out.append(escape(v)._s if c.escapes else str(v))
        return run
    def _until(self, *ends):  # the parts up to one of these; (them, its word, what stands behind it)
        all = self.nodes(*ends)
        body, line = self.parts[self.i][1], self.parts[self.i][2]
        self.i += 1
        word = re.match(r"\w*", body).group(0)
        return all, word, _Reader(self.env, body[len(word):], line)
    def do_if(self, r, line):
        cases, word = [], "if"
        while word != "endif":
            cond = r.tuple() if word != "else" else lambda c: True
            r.end()
            all, word, r = self._until("elif", "else", "endif")
            cases.append((cond, all))
        def run(c, out):
            for cond, all in cases:
                if cond(c):
                    for f in all: f(c, out)
                    return
        return run
    def _targets(self, r):
        all, many = [], False
        while True:
            if r.take("("):
                all.append(self._targets(r))
                r.need(")")
            else: all.append(r.name())
            if not r.take(","): break
            many = True
        return all if many else all[0]
    def do_for(self, r, line):
        to = self._targets(r)
        r.need("in")
        over = r.tuple(True)
        only = r.expr() if r.take("if") else None
        deep = r.take("recursive")
        r.end()
        body, word, r = self._until("endfor", "else")
        other = []
        if word == "else": other, word, r = self._until("endfor")
        def one(c, out, all, depth):
            all = list(all)
            if only:
                keep = []
                for x in all:
                    c.rooms.append({})
                    _give(c.rooms[-1], to, x)
                    if only(c): keep.append(x)
                    c.rooms.pop()
                all = keep
            if not all:
                for f in other: f(c, out)
                return
            def again(inner):
                part = []
                one(c, part, inner, depth + 1)
                return Markup("".join(part))
            loop = _Loop(all, depth, again)
            for x in all:
                c.rooms.append({"loop": loop})
                _give(c.rooms[-1], to, x)
                try:
                    for f in body: f(c, out)
                finally: c.rooms.pop()
                loop.index0 += 1
        return lambda c, out: one(c, out, over(c), 1)
    def do_set(self, r, line):
        to = None
        name = r.name()
        if r.take("."): to = r.name()
)py" R"py(        names = [name]
        while r.take(","): names.append(r.name())
        if r.take("="):
            f = r.tuple()
            r.end()
        else:
            deep = r.filters(lambda c: c.rooms[-1]["\0"]) if r.at("|") else None
            all = self._until("endset")[0]
            def f(c):
                s = c.text(all)
                if not deep: return s
                c.rooms.append({"\0": s})
                try: return deep(c)
                finally: c.rooms.pop()
        def run(c, out):
            v = f(c)
            if to: setattr(c.get(name), to, v)
            else: _give(c.rooms[-1], names if len(names) > 1 else name, v)
        return run
    def do_block(self, r, line):
        name = r.name()
        if name in self.blocks: r.wrong("block %r defined twice" % name)
        self.blocks[name] = []
        self.blocks[name] = self._until("endblock")[0]
        def run(c, out):
            if not c.skips: out.append(str(_block(c, name, 0)))
        return run
    def do_extends(self, r, line):
        f = r.tuple()
        self.over = f
        return None
    def do_include(self, r, line):
        f, missing, alone = r.expr(), False, False
        if r.take("ignore"): r.need("missing"); missing = True
        if r.take("without"): alone = True
        def run(c, out):
            names = f(c)
            try: t = c.env.select_template(names if isinstance(names, (list, tuple)) else [names])
            except TemplateNotFound:
                if missing: return
                raise
            was, c.blocks = c.blocks, {}
            try: t._run(c if not alone else _Names(c.env, {}, c.escapes), out)
            finally: c.blocks = was
        return run
    def do_macro(self, r, line):
        name = r.name()
        fn = self._macro(r, name, "endmacro")
        def run(c, out): c.rooms[-1][name] = fn(c)
        return run
    def _macro(self, r, name, end):
        params = []
        if r.take("("):
            while not r.take(")"):
                if params: r.need(",")
                params.append((r.name(), r.expr() if r.take("=") else None))
        def made(all):
            def fn(c):
                rooms = list(c.rooms)
                def call(*args, **named):
                    caller, room = named.pop("caller", None), {}
                    was, c.rooms = c.rooms, rooms + [room]
                    try:
                        for i in range(len(params)):
                            k, f = params[i]
                            room[k] = args[i] if i < len(args) else named.pop(k) if k in named else f(c) if f else c.env.undefined("parameter %r was not provided" % k)
                        room["varargs"], room["kwargs"] = args[len(params):], named
                        if caller: room["caller"] = caller
                        return c.text(all)
                    finally: c.rooms = was
                return call
            return fn
        return made(self._until(end)[0]) if end != "endcall" else (params, made)
    def do_call(self, r, line):
        params, made = self._macro(r, "caller", "endcall")
        call = _Late(r)
        fn = made(self._until("endcall")[0])
        def run(c, out): out.append(str(call.run(c, fn(c))))
        return run
    def do_filter(self, r, line):
        f = _Reader(self.env, "x|" + " ".join([str(repr(v) if k == "s" else v) for k, v in r.all[:-1]]), line)
        f.i = 1
        g, all = f.filters(lambda c: c.rooms[-1]["\0"]), self._until("endfilter")[0]
        def run(c, out):
            s = c.text(all)
            c.rooms.append({"\0": s})
            try: out.append(str(g(c)))
            finally: c.rooms.pop()
        return run
    def do_with(self, r, line):
        sets = []
        while r.all[r.i][0] != "e":
            if sets: r.need(",")
            n = r.name()
            r.need("=")
            sets.append((n, r.expr()))
        all = self._until("endwith")[0]
        def run(c, out):
            room = {}
            for n, f in sets: room[n] = f(c)
            c.rooms.append(room)
            try:
                for f in all: f(c, out)
            finally: c.rooms.pop()
        return run
    def do_autoescape(self, r, line):
        f, all = r.expr(), self._until("endautoescape")[0]
        def run(c, out):
            was, c.escapes = c.escapes, f(c)
            try:
                for g in all: g(c, out)
            finally: c.escapes = was
        return run
    def do_do(self, r, line):
        f = r.tuple()
        def run(c, out): f(c)
        return run
    def do_import(self, r, line):
        f = r.expr()
        r.need("as")
        name = r.name()
        def run(c, out): c.rooms[-1][name] = c.env.get_template(f(c)).module
        return run
    def do_from(self, r, line):
        f, names = r.expr(), []
        r.need("import")
        while r.all[r.i][0] != "e" and not r.at("with", "without"):
            n = r.name()
            names.append((n, r.name() if r.take("as") else n))
            r.take(",")
        def run(c, out):
            m = c.env.get_template(f(c)).module
            for n, to in names: c.rooms[-1][to] = getattr(m, n)
        return run
class _Late:  # {% call macro(...) %}: the macro is given what stands in the block as caller()
    def __init__(self, r):
        self.fn = r.thing()
        while r.take("."): self.fn = r._attr(self.fn, r.name())
        r.need("(")
        self.given = r.given()
        r.end()
    def run(self, c, caller):
        args, named = self.given(c)
        named["caller"] = caller
        return self.fn(c)(*args, **named)
def _give(room, to, v):
    if isinstance(to, str): room[to] = v
    else:
        v = list(v)
        if len(v) != len(to): raise ValueError(("not enough" if len(v) < len(to) else "too many") + " values to unpack (expected %d%s)" % (len(to), ", got %d" % len(v) if len(v) < len(to) else ""))
        for i in range(len(to)): _give(room, to[i], v[i])
class _Module:
    def __init__(self, names):
        for k, v in names.items(): setattr(self, k, v)
class Template:
    def __init__(self, source, name=None, environment=None, **options):
        self.environment, self.name = environment or Environment(**options), name
        a = self.environment.autoescape
        self._escapes = a(name) if callable(a) else a
        m = _Maker(self.environment, source, self._escapes)
        self._root, self._blocks, self._over = m.root, m.blocks, getattr(m, "over", None)
    def _run(self, c, out):
        for n, all in self._blocks.items(): c.blocks.setdefault(n, []).append(all)
        was, c.skips = c.skips, bool(self._over)
        rest = [] if self._over else out
        for f in self._root: f(c, rest)
        c.skips = was
        if self._over:
            t = self._over(c)
            (t if isinstance(t, Template) else self.environment.get_template(t))._run(c, out)
    def render(self, *args, **named):
        given = dict(args[0]) if args else {}
        given.update(named)
        out = []
        self._run(_Names(self.environment, given, self._escapes), out)
        return "".join(out)
    def generate(self, *args, **named): yield self.render(*args, **named)
    @property
    def module(self):
        c = _Names(self.environment, {}, self._escapes)
        self._run(c, [])
        return _Module(c.rooms[1])
    def __repr__(self): return "<Template %r>" % (self.name or "memory:7f9c1b50")
class BaseLoader:
    def get_source(self, environment, name): raise TemplateNotFound(name)
class FileSystemLoader(BaseLoader):
    def __init__(self, searchpath, encoding="utf-8", followlinks=False): self.searchpath = [str(searchpath)] if not isinstance(searchpath, (list, tuple)) else [str(p) for p in searchpath]
    def get_source(self, environment, name):
        for p in self.searchpath:
            f = os.path.join(p, name)
            if os.path.isfile(f):
                with open(f, encoding="utf-8") as h: return h.read(), f, None
        raise TemplateNotFound(name)
class PackageLoader(FileSystemLoader):
    def __init__(self, package_name, package_path="templates", encoding="utf-8"): super().__init__(package_path)
class DictLoader(BaseLoader):
    def __init__(self, mapping): self.mapping = mapping
    def get_source(self, environment, name):
        if name not in self.mapping: raise TemplateNotFound(name)
        return self.mapping[name], None, None
class FunctionLoader(BaseLoader):
    def __init__(self, load_func): self.load_func = load_func
    def get_source(self, environment, name):
        s = self.load_func(name)
        if s is None: raise TemplateNotFound(name)
        return (s, None, None) if isinstance(s, str) else s
class ChoiceLoader(BaseLoader):
    def __init__(self, loaders): self.loaders = loaders
    def get_source(self, environment, name):
        for l in self.loaders:
            try: return l.get_source(environment, name)
            except TemplateNotFound: pass
        raise TemplateNotFound(name)
def select_autoescape(enabled_extensions=("html", "htm", "xml"), disabled_extensions=(), default_for_string=True, default=False):
    def of(name):
        if name is None: return default_for_string
        name = name.lower()
        return True if any([name.endswith("." + x) for x in enabled_extensions]) else False if any([name.endswith("." + x) for x in disabled_extensions]) else default
    return of
class Environment:
    def __init__(self, loader=None, autoescape=False, trim_blocks=False, lstrip_blocks=False, undefined=Undefined, keep_trailing_newline=False, auto_reload=True, extensions=(), cache_size=400, optimized=True, newline_sequence="\n", enable_async=False):
        self.loader, self.autoescape, self.trim_blocks, self.lstrip_blocks, self.undefined, self.keep_trailing_newline, self.auto_reload = loader, autoescape, trim_blocks, lstrip_blocks, undefined, keep_trailing_newline, auto_reload
        self.filters, self.tests, self._cache = dict(_filters), {}, {}
        self.globals = {"range": range, "dict": dict, "namespace": _Space, "cycler": _Cycler, "joiner": _Joiner, "lipsum": lambda n=5, html=True, min=20, max=100: "Lorem ipsum dolor sit amet."}
    def from_string(self, source, globals=None, template_class=None): return Template(source, None, self)
    def get_template(self, name, parent=None, globals=None):
        if isinstance(name, Template): return name
        if not self.loader: raise TypeError("no loader for this environment specified")
        s = self.loader.get_source(self, name)[0]
        old = self._cache.get(name)
        if old and old[0] == s: return old[1]
        t = Template(s, name, self)
        self._cache[name] = (s, t)
        return t
    def select_template(self, names, parent=None, globals=None):
        for n in names:
            try: return self.get_template(n)
            except TemplateNotFound:
                if n is names[-1]: raise
    get_or_select_template = lambda self, n, **more: self.select_template(n) if isinstance(n, (list, tuple)) else self.get_template(n)
    def list_templates(self): return []
    def add_extension(self, x): pass
)py", nullptr},
    {"werkzeug", kPi, R"py(
__version__ = "3.1.3"
)py", nullptr},
    {"werkzeug.exceptions", kPi, R"py(
import _web
from html import escape as _escape
_words = {400: "The browser (or proxy) sent a request that this server could not understand.", 401: "The server could not verify that you are authorized to access the URL requested. You either supplied the wrong credentials (e.g. a bad password), or your browser doesn't understand how to supply the credentials required.",
    403: "You don't have the permission to access the requested resource. It is either read-protected or not readable by the server.", 404: "The requested URL was not found on the server. If you entered the URL manually please check your spelling and try again.",
    405: "The method is not allowed for the requested URL.", 406: "The resource identified by the request is only capable of generating response entities which have content characteristics not acceptable according to the accept headers sent in the request.",
    409: "A conflict happened while processing the request. The resource might have been modified while the request was being processed.", 410: "The requested URL is no longer available on this server and there is no forwarding address. If you followed a link from a foreign page, please contact the author of this page.",
    413: "The data value transmitted exceeds the capacity limit.", 415: "The server does not support the media type transmitted in the request.", 418: "This server is a teapot, not a coffee machine", 422: "The request was well-formed but was unable to be followed due to semantic errors.",
    429: "This user has exceeded an allotted request count. Try again later.", 500: "The server encountered an internal error and was unable to complete your request. Either the server is overloaded or there is an error in the application.",
    501: "The server does not support the action requested by the browser.", 502: "The proxy server received an invalid response from an upstream server.", 503: "The server is temporarily unable to service your request due to maintenance downtime or capacity problems. Please try again later.", 504: "The connection to an upstream server timed out."}
class HTTPException(Exception):
    code = description = None
    def __init__(self, description=None, response=None):
        super().__init__()
        if description is not None: self.description = description
        elif self.description is None: self.description = _words.get(self.code)
        self.response = response
    @property
    def name(self): return "Internal Server Error" if self.code is None else _web.WORDS.get(self.code, "Unknown Error").replace("I'm a Teapot", "I'm a teapot")
    def __str__(self): return "%s %s: %s" % (self.code if self.code is not None else "???", self.name, self.description)
    def __repr__(self): return "<%s '%s: %s'>" % (type(self).__name__, self.code if self.code is not None else "???", self.name)
    def get_description(self, *args): return "<p>%s</p>" % _escape(self.description or "", False).replace("\n", "<br>") if self.description else ""
    def get_body(self, *args): return "<!doctype html>\n<html lang=en>\n<title>%s %s</title>\n<h1>%s</h1>\n%s\n" % (self.code, _escape(self.name), _escape(self.name), self.get_description())
    def get_response(self, *args):
        from flask import Response
        return self.response or Response(self.get_body(), self.code, mimetype="text/html")
class BadRequest(HTTPException): code = 400
class BadRequestKeyError(BadRequest, KeyError):
    def __init__(self, arg=None, *args):
        super().__init__()
        self.args = (arg,) if arg is not None else ()
class SecurityError(BadRequest): pass
class Unauthorized(HTTPException): code = 401
class Forbidden(HTTPException): code = 403
class NotFound(HTTPException): code = 404
class MethodNotAllowed(HTTPException):
    code = 405
    def __init__(self, valid_methods=None, description=None, response=None):
        super().__init__(description, response)
        self.valid_methods = valid_methods
class NotAcceptable(HTTPException): code = 406
class Conflict(HTTPException): code = 409
class Gone(HTTPException): code = 410
class RequestEntityTooLarge(HTTPException): code = 413
class UnsupportedMediaType(HTTPException): code = 415
class ImATeapot(HTTPException): code = 418
class UnprocessableEntity(HTTPException): code = 422
class TooManyRequests(HTTPException): code = 429
class InternalServerError(HTTPException):
    code = 500
    def __init__(self, description=None, response=None, original_exception=None):
        self.original_exception = original_exception
        super().__init__(description, response)
class NotImplemented(HTTPException): code = 501
class BadGateway(HTTPException): code = 502
class ServiceUnavailable(HTTPException): code = 503
class GatewayTimeout(HTTPException): code = 504
default_exceptions = {c.code: c for c in (BadRequest, Unauthorized, Forbidden, NotFound, MethodNotAllowed, NotAcceptable, Conflict, Gone, RequestEntityTooLarge, UnsupportedMediaType, ImATeapot, UnprocessableEntity, TooManyRequests, InternalServerError, NotImplemented,
    BadGateway, ServiceUnavailable, GatewayTimeout)}
def abort(status, *args, **named):
    if type(status) is not int and not hasattr(status, "value"): raise HTTPException(response=status)
    status = int(status)
    if status not in default_exceptions: raise LookupError("no exception for %r" % status)
    raise default_exceptions[status](*args, **named)
)py", nullptr},
    {"werkzeug.utils", kPi, R"py(
def secure_filename(name):
    name = "_".join(name.replace("/", " ").replace("\\", " ").split())
    s = "".join([c for c in name if c.isalnum() and ord(c) < 128 or c in "_.-"])
    return s.strip("._")
def redirect(location, code=302, Response=None):
    import flask
    return flask.redirect(location, code)
)py", nullptr},
    {"werkzeug.security", kPi, R"py(
import hashlib, random, hmac
def generate_password_hash(password, method="scrypt", salt_length=16):
    salt = "".join([random.choice("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") for i in range(salt_length)])
    return "sha256$%s$%s" % (salt, hashlib.sha256((salt + password).encode()).hexdigest())
def check_password_hash(pwhash, password):
    if pwhash.count("$") < 2: return False
    _, salt, h = pwhash.split("$", 2)
    return h == hashlib.sha256((salt + password).encode()).hexdigest()
)py", nullptr},
    {"werkzeug.datastructures", kPi, R"py(
import _web
from werkzeug.exceptions import BadRequestKeyError
class MultiDict:  # a name can have several values
    def __init__(self, all=None):
        self._all = []
        for k, v in (all.items(True) if isinstance(all, MultiDict) else all.items() if hasattr(all, "items") else all or []):
            for x in (v if isinstance(v, (list, tuple)) else [v]): self._all.append((k, x))
    def __getitem__(self, k):
        for n, v in self._all:
            if n == k: return v
        raise BadRequestKeyError(k)
    def get(self, k, default=None, type=None):
        for n, v in self._all:
            if n != k: continue
            if type is None: return v
            try: return type(v)
            except (ValueError, TypeError): return default
        return default
    def getlist(self, k, type=None):
        out = []
        for n, v in self._all:
            if n != k: continue
            try: out.append(type(v) if type else v)
            except (ValueError, TypeError): pass
        return out
    def __contains__(self, k): return any([n == k for n, v in self._all])
    def __iter__(self): return iter(self.keys())
    def __len__(self): return len(self.keys())
    def __bool__(self): return bool(self._all)
    def __eq__(self, b): return self._all == b._all if isinstance(b, MultiDict) else self.to_dict() == b
    def keys(self):
        out = []
        for n, v in self._all:
            if n not in out: out.append(n)
        return out
    def items(self, multi=False): return list(self._all) if multi else [(k, self[k]) for k in self.keys()]
    def values(self): return [self[k] for k in self.keys()]
    def lists(self): return [(k, self.getlist(k)) for k in self.keys()]
    def to_dict(self, flat=True): return {k: self[k] if flat else self.getlist(k) for k in self.keys()}
    def __repr__(self): return "ImmutableMultiDict(%r)" % self._all
ImmutableMultiDict = MultiDict
class Headers(_web.Headers): pass
class FileStorage:
    def __init__(self, stream=None, filename=None, name=None, content_type=None, content_length=None, headers=None):
        self.stream, self.filename, self.name, self.content_type, self.headers = stream, filename, name, content_type, headers
        self.mimetype = (content_type or "").split(";")[0]
    def read(self, *args): return self.stream.read(*args)
    def seek(self, *args): return self.stream.seek(*args)
    def save(self, dst, buffer_size=16384):
        data = self.stream.read()
        if hasattr(dst, "write"): dst.write(data)
        else:
            with open(dst, "wb") as f: f.write(data)
    def close(self): pass
    def __bool__(self): return bool(self.filename)
    def __repr__(self): return "<FileStorage: %r (%r)>" % (self.filename, self.content_type)
)py", nullptr},
    {"werkzeug.serving", kPi, R"py(
def make_server(host, port, app, threaded=False, processes=1, request_handler=None, passthrough_errors=False, ssl_context=None):
    import flask
    return flask._Server(app, host, port, threaded)
def run_simple(hostname, port, application, use_reloader=False, use_debugger=False, threaded=False, **more): application.run(hostname, port, threaded=threaded)
class WSGIRequestHandler: pass
)py", nullptr},
    {"flask.json", kPi, R"py(
from json import dumps, loads, dump, load
from flask import jsonify
)py", nullptr},
    {"flask.views", kPi, R"py(
class View:
    methods, init_every_request = None, True
    @classmethod
    def as_view(cls, name, *args, **named):
        def view(**given): return cls(*args, **named).dispatch_request(**given)
        view.methods = cls.methods or [m.upper() for m in ("get", "post", "put", "patch", "delete") if hasattr(cls, m)] or None
        return view
class MethodView(View):
    def dispatch_request(self, **given):
        from flask import request
        return getattr(self, request.method.lower() if request.method != "HEAD" or hasattr(self, "head") else "get")(**given)
)py", nullptr},
    {"flask", kPi, R"py(
import socket, threading, time, os, sys, re, logging, traceback, mimetypes, json as _json, _web, _net
import jinja2, base64 as _base64
from io import BytesIO
from urllib.parse import parse_qsl, unquote, quote, urlencode, urlsplit
from markupsafe import Markup, escape
from werkzeug.datastructures import MultiDict, FileStorage, Headers
from werkzeug.exceptions import HTTPException, BadRequest, NotFound, MethodNotAllowed, InternalServerError, RequestEntityTooLarge, UnsupportedMediaType, abort, default_exceptions
__version__ = "3.1.1"
_now, _log = threading.local(), logging.getLogger("werkzeug")
_no_request = "Working outside of request context.\n\nThis typically means that you attempted to use functionality that needed\nan active HTTP request. Consult the documentation on testing for\ninformation about how to avoid this problem."
def _at(name, words=_no_request):
    x = getattr(_now, name, None)
    if x is None: raise RuntimeError(words)
    return x
class Request:
    def __init__(self, app, method, target, headers, body, remote_addr, scheme="http"):
        self.app, self.method, self.headers, self._body, self.remote_addr, self.scheme = app, method, headers, body, remote_addr, scheme
        path, _, query = target.partition("?")
        self.path, self.query_string, self.full_path, self.host = unquote(path), query.encode(), unquote(path) + "?" + query, headers.get("Host") or "localhost"
        self.args, self._parsed, self.view_args, self.endpoint, self.url_rule, self.blueprint = MultiDict(parse_qsl(query, True)), None, {}, None, None, None
        self.content_type = headers.get("Content-Type")
        self.mimetype = (self.content_type or "").split(";")[0].strip().lower()
        self.content_length, self.is_secure, self.root_path, self.script_root, self.environ = headers.get("Content-Length", type=int), False, "", "", {"REMOTE_ADDR": remote_addr, "REQUEST_METHOD": method, "PATH_INFO": self.path}
        self.host_url = self.url_root = scheme + "://" + self.host + "/"
        self.base_url = self.host_url[:-1] + quote(self.path, "/%")
        self.url = self.base_url + ("?" + query if query else "")
        self.referrer, self.user_agent = headers.get("Referer"), _Agent(headers.get("User-Agent") or "")
        self.cookies = MultiDict([(k, _unquoted(v)) for k, _, v in [x.strip().partition("=") for x in (headers.get("Cookie") or "").split(";")] if k])
    @property
    def data(self): return self._body
    def get_data(self, cache=True, as_text=False, parse_form_data=False): return self._body.decode("utf-8", "replace") if as_text else self._body
    @property
    def stream(self): return BytesIO(self._body)
    def _forms(self):
        if self._parsed is None:
            form, files = [], []
            if self.mimetype == "application/x-www-form-urlencoded": form = parse_qsl(self._body.decode(), True)
            elif self.mimetype == "multipart/form-data":
                for x in self.content_type.split(";")[1:]:
                    k, _, v = x.strip().partition("=")
                    if k == "boundary":
                        for name, file, kind, data in _web.pieces(v.strip('"').encode(), self._body):
                            if file is None: form.append((name, data.decode("utf-8", "replace")))
                            else: files.append((name, FileStorage(BytesIO(data), file, name, kind)))
            self._parsed = MultiDict(form), MultiDict(files)
        return self._parsed
    @property
    def form(self): return self._forms()[0]
    @property
    def files(self): return self._forms()[1]
    @property
    def values(self): return MultiDict(self.args.items(True) + self.form.items(True))
    @property
    def is_json(self): return self.mimetype == "application/json" or (self.mimetype[:12] == "application/" and self.mimetype[-5:] == "+json")
    @property
    def json(self): return self.get_json()
    def get_json(self, force=False, silent=False, cache=True):
        if not (force or self.is_json):
            if silent: return None
            raise UnsupportedMediaType("Did not attempt to load JSON data because the request Content-Type was not 'application/json'.")
        try: return _json.loads(self._body.decode())
        except ValueError as e:
            if silent: return None
            raise BadRequest("Failed to decode JSON object: %s" % e if self.app.debug else "The browser (or proxy) sent a request that this server could not understand.")
    @property
    def authorization(self):
        kind, _, x = (self.headers.get("Authorization") or "").partition(" ")
        return _Basic(_base64.b64decode(x).decode()) if kind.lower() == "basic" else None
    @property
    def is_xhr(self): return (self.headers.get("X-Requested-With") or "").lower() == "xmlhttprequest"
    def __repr__(self): return "<Request %r [%s]>" % (self.url, self.method)
def _unquoted(v): return v[1:-1] if v[:1] == '"' and v[-1:] == '"' else v
class _Agent:
    def __init__(self, s): self.string = s
    def __str__(self): return self.string
class _Basic:
    def __init__(self, s):
        self.type = "basic"
        self.username, _, self.password = s.partition(":")
class Response:
    default_mimetype = "text/html"
    def __init__(self, response=None, status=None, headers=None, mimetype=None, content_type=None, direct_passthrough=False):
        self.headers = Headers(headers)
        if content_type is None and not (mimetype is None and "Content-Type" in self.headers):
            content_type = mimetype or self.default_mimetype
            if (content_type[:5] == "text/" or content_type in ("application/xml", "application/javascript")) and "charset" not in content_type: content_type += "; charset=utf-8"
        if content_type: self.headers["Content-Type"] = content_type
        self.status, self._each = status if status is not None else 200, None
        if response is None: self._data = b""
        elif isinstance(response, (str, bytes, bytearray, Markup)): self.data = response
        else: self._data, self._each = None, response
    @property
    def status(self): return "%d %s" % (self.status_code, self._word)
    @status.setter
    def status(self, x):
        if isinstance(x, str): x, _, self._word = x.partition(" ")
        else: self._word = ""
        self.status_code = int(x)
        self._word = self._word or _web.WORDS.get(self.status_code, "UNKNOWN").upper()
    @property
    def data(self):
        if self._each is not None: self._data, self._each = b"".join([x.encode() if isinstance(x, str) else bytes(x) for x in self._each]), None
        return self._data
    @data.setter
    def data(self, x): self._data, self._each = str(x).encode() if isinstance(x, (str, Markup)) else bytes(x), None
    def get_data(self, as_text=False): return self.data.decode() if as_text else self.data
    def set_data(self, x): self.data = x
    @property
    def text(self): return self.data.decode()
    @property
    def json(self): return _json.loads(self.data.decode())
    def get_json(self, force=False, silent=False): return self.json
    @property
    def response(self): return [self._data] if self._each is None else self._each
    @property
    def is_streamed(self): return self._each is not None
    @property
    def content_type(self): return self.headers.get("Content-Type")
    @content_type.setter
    def content_type(self, x): self.headers["Content-Type"] = x
    @property
    def mimetype(self): return (self.content_type or "").split(";")[0]
    @mimetype.setter
    def mimetype(self, x): self.headers["Content-Type"] = x
    @property
    def content_length(self): return len(self._data) if self._each is None else None
    @property
    def location(self): return self.headers.get("Location")
    def set_cookie(self, key, value="", max_age=None, expires=None, path="/", domain=None, secure=False, httponly=False, samesite=None, **more):
        s = "%s=%s" % (key, value)
        if domain: s += "; Domain=" + domain
        if expires is not None: s += "; Expires=" + (_web.date(expires) if isinstance(expires, (int, float)) else str(expires))
        if max_age is not None: s += "; Max-Age=%d" % max_age
        self.headers.add("Set-Cookie", s + ("; Secure" if secure else "") + ("; HttpOnly" if httponly else "") + "; Path=" + path + ("; SameSite=" + samesite if samesite else ""))
    def delete_cookie(self, key, path="/", domain=None, **more): self.set_cookie(key, "", 0, 0, path, domain)
    def __repr__(self): return "<Response %s [%s]>" % ("streamed" if self._each is not None else "%d bytes" % len(self._data), self.status)
class _Settings:  # app.config: a dict with more to it
    def __init__(self, all): self._all = all
    def __getitem__(self, k): return self._all[k]
    def __setitem__(self, k, v): self._all[k] = v
    def __contains__(self, k): return k in self._all
    def __iter__(self): return iter(self._all)
    def get(self, k, otherwise=None): return self._all.get(k, otherwise)
    def update(self, all=None, **more):
        self._all.update(all or {})
        self._all.update(more)
    from_mapping = update
    def setdefault(self, k, v): return self._all.setdefault(k, v)
    def pop(self, *args): return self._all.pop(*args)
    def items(self): return self._all.items()
    def keys(self): return self._all.keys()
    def from_object(self, x):
        for k in dir(x):
            if k.isupper(): self._all[k] = getattr(x, k)
class _Rule:
    def __init__(self, rule, endpoint, methods, view, defaults=None):
        self.rule, self.endpoint, self.methods, self.view, self.names, self.defaults = rule, endpoint, methods, view, [], defaults or {}
        way, self.parts = "", []
        for text, kind, name in re.findall(r"([^<]*)(?:<(?:([a-z]+)(?:\([^)]*\))?:)?(\w+)>)?", rule):
            way += re.escape(text)
            if text: self.parts.append((text, None))
            if name:
                self.names.append((name, {"int": int, "float": float}.get(kind, str)))
                self.parts.append((None, name))
                way += {"int": r"(\d+)", "float": r"(\d+\.\d+)", "path": r"([^/].*?)", "uuid": r"([0-9A-Fa-f-]{36})"}.get(kind, r"([^/]+)")
        self._way = re.compile("^" + way + "$")
    def match(self, path):
        m = self._way.match(path)
        if not m: return None
        out = dict(self.defaults)
        for i in range(len(self.names)): out[self.names[i][0]] = self.names[i][1](m.group(i + 1))
        return out
    def build(self, given):
        out = ""
        for text, name in self.parts:
            if name is not None and name not in given: return None
            out += text if name is None else quote(str(given.pop(name)), "/")
        return out
    def __repr__(self): return "<Rule %r (%s) -> %s>" % (self.rule, ", ".join(sorted(self.methods)), self.endpoint)
class _Table:
    def __init__(self): self._rules = []
    def iter_rules(self, endpoint=None): return iter([r for r in self._rules if endpoint is None or r.endpoint == endpoint])
class _Scaffold:  # what an application and a blueprint have in common
    def route(self, rule, **options):
        def give(fn):
            self.add_url_rule(rule, options.pop("endpoint", None), fn, **options)
            return fn
        return give
    def get(self, rule, **options): return self.route(rule, methods=["GET"], **options)
    def post(self, rule, **options): return self.route(rule, methods=["POST"], **options)
    def put(self, rule, **options): return self.route(rule, methods=["PUT"], **options)
    def delete(self, rule, **options): return self.route(rule, methods=["DELETE"], **options)
    def patch(self, rule, **options): return self.route(rule, methods=["PATCH"], **options)
    def before_request(self, fn):
        self._before.append((self._of, fn))
        return fn
    def after_request(self, fn):
        self._after.append((self._of, fn))
        return fn
    def teardown_request(self, fn):
        self._ends.append((self._of, fn))
        return fn
    def errorhandler(self, what):
        def give(fn):
            self.register_error_handler(what, fn)
            return fn
        return give
    def register_error_handler(self, what, fn): self._errors.append((self._of, what, fn))
    def context_processor(self, fn):
        self._more.append(fn)
        return fn
class Blueprint(_Scaffold):
    def __init__(self, name, import_name, static_folder=None, static_url_path=None, template_folder=None, url_prefix=None, **more):
        self.name, self.import_name, self.url_prefix, self.template_folder, self._of = name, import_name, url_prefix, template_folder, name
        self._rules, self._before, self._after, self._ends, self._errors, self._more = [], [], [], [], [], []
    def add_url_rule(self, rule, endpoint=None, view_func=None, **options): self._rules.append((rule, endpoint or getattr(view_func, "__name__", None), view_func, options))
    def app_errorhandler(self, what):
        def give(fn):
            self._errors.append((None, what, fn))
            return fn
        return give
class _Filters:  # {{ get_flashed_messages() }} and others, in every page
    pass
def _named():  # an app that is the program itself has the name of its file
    import _core
    at = _core.listed()
    return at.rsplit("/", 1)[-1].rsplit(".", 1)[0] if at else "main"
class Flask(_Scaffold):
    request_class, response_class, test_request_context = Request, Response, None
    def __init__(self, import_name, static_url_path=None, static_folder="static", template_folder="templates", instance_path=None, root_path=None, **more):
        self.import_name, self.name, self.static_folder, self.template_folder, self.root_path = import_name, _named() if import_name == "__main__" else import_name, static_folder, template_folder, root_path or os.getcwd()
        self.static_url_path = static_url_path if static_url_path is not None else "/" + (static_folder or "static").rpartition("/")[2]
        self.config = _Settings({"DEBUG": False, "TESTING": False, "SECRET_KEY": None, "MAX_CONTENT_LENGTH": None, "SEND_FILE_MAX_AGE_DEFAULT": None, "PERMANENT_SESSION_LIFETIME": 2678400, "SESSION_COOKIE_NAME": "session", "TEMPLATES_AUTO_RELOAD": None})
        self.url_map, self.view_functions, self.blueprints, self._of, self._firsts, self.extensions = _Table(), {}, {}, None, [], {}
        self._before, self._after, self._ends, self._errors, self._more = [], [], [], [], []
        self.jinja_env = jinja2.Environment(loader=jinja2.FileSystemLoader(os.path.join(self.root_path, template_folder)), autoescape=lambda name: name is None or name.endswith((".html", ".htm", ".xml", ".xhtml", ".svg")))
        self.jinja_options, self.logger = {}, logging.getLogger(self.name)
        self.jinja_env.globals.update({"url_for": url_for, "get_flashed_messages": get_flashed_messages, "config": self.config, "request": request, "session": session, "g": g})
        if static_folder: self.add_url_rule(self.static_url_path + "/<path:filename>", "static", self.send_static_file)
    @property
    def debug(self): return self.config["DEBUG"]
    @debug.setter
    def debug(self, on): self.config["DEBUG"] = on
    @property
)py" R"py(    def secret_key(self): return self.config["SECRET_KEY"]
    @secret_key.setter
    def secret_key(self, k): self.config["SECRET_KEY"] = k
    @property
    def testing(self): return self.config["TESTING"]
    @testing.setter
    def testing(self, on): self.config["TESTING"] = on
    def send_static_file(self, filename): return send_from_directory(self.static_folder, filename)
    def add_url_rule(self, rule, endpoint=None, view_func=None, provide_automatic_options=None, methods=None, defaults=None, strict_slashes=True, **more):
        if rule[:1] != "/": raise ValueError("URL rule %r must start with a slash." % rule)
        methods = methods or getattr(view_func, "methods", None) or ["GET"]
        if isinstance(methods, str): raise TypeError("Allowed methods must be a list of strings, for example: @app.route(..., methods=[\"POST\"])")
        endpoint, names = endpoint or view_func.__name__, set([m.upper() for m in methods])
        if endpoint in self.view_functions and self.view_functions[endpoint] is not view_func and view_func: raise AssertionError("View function mapping is overwriting an existing endpoint function: " + endpoint)
        self.view_functions[endpoint] = view_func
        r = _Rule(rule, endpoint, names | {"OPTIONS"} | ({"HEAD"} if "GET" in names else set()), view_func, defaults)
        # (what is written out comes before what has a gap in it)
        at = len(self.url_map._rules)
        while at > 0 and len(self.url_map._rules[at - 1].names) > len(r.names): at -= 1
        self.url_map._rules.insert(at, r)
    def register_blueprint(self, b, url_prefix=None, **more):
        prefix = url_prefix if url_prefix is not None else b.url_prefix or ""
        self.blueprints[b.name] = b
        for rule, endpoint, fn, options in b._rules: self.add_url_rule(prefix + rule if rule != "/" or not prefix else prefix + "/", b.name + "." + endpoint, fn, **options)
        self._before += b._before
        self._after += b._after
        self._ends += b._ends
        self._errors += b._errors
        self._more += b._more
    def before_first_request(self, fn):
        self._firsts.append(fn)
        return fn
    def teardown_appcontext(self, fn): return self.teardown_request(fn)
    def template_filter(self, name=None):
        def give(fn):
            self.jinja_env.filters[name or fn.__name__] = fn
            return fn
        return give
    def template_global(self, name=None):
        def give(fn):
            self.jinja_env.globals[name or fn.__name__] = fn
            return fn
        return give
    def template_test(self, name=None):
        def give(fn):
            self.jinja_env.tests[name or fn.__name__] = fn
            return fn
        return give
    def app_context(self): return _Within(self)
    def test_request_context(self, path="/", method="GET", data=None, json=None, headers=None): return _Within(self, self._made(method, path, data, json, headers))
    def test_client(self, use_cookies=True): return _Tester(self)
    def _made(self, method, path, data=None, json=None, headers=None):
        h = Headers(headers)
        h.setdefault("Host", "localhost")
        if json is not None: data, h["Content-Type"] = _json.dumps(json), "application/json"
        elif isinstance(data, dict): data, h["Content-Type"] = urlencode(data, True), "application/x-www-form-urlencoded"
        body = data.encode() if isinstance(data, str) else data or b""
        if body: h["Content-Length"] = str(len(body))
        return Request(self, method, path, h, body, "127.0.0.1")
    # ---- One request
    def _find(self, r):
        allowed = set()
        for rule in self.url_map._rules:
            given = rule.match(r.path)
            if given is None:
                if rule.rule[-1:] == "/" and r.path[-1:] != "/" and rule.match(r.path + "/") is not None and r.method in rule.methods: return None, redirect(r.path + "/" + ("?" + r.query_string.decode() if r.query_string else ""), 308)
                continue
            if r.method in rule.methods: return rule, given
            allowed |= rule.methods
        raise MethodNotAllowed(sorted(allowed)) if allowed else NotFound()
    def _handler(self, e):
        code = getattr(e, "code", None) if isinstance(e, HTTPException) else None
        for of, what, fn in self._errors:
            if type(what) is int and what == code: return fn
        for c in type(e).__mro__ if hasattr(type(e), "__mro__") else ():
            for of, what, fn in self._errors:
                if what is c: return fn
        for of, what, fn in self._errors:
            if type(what) is not int and isinstance(e, what): return fn
    def answer(self, r):  # the response to it
        _now.request, _now.app, _now.g, _now.session, _now.late = r, self, _Room(), None, []
        try:
            while self._firsts: self._firsts.pop(0)()
            try:
                a = lost = moved = None
                try:
                    rule, given = self._find(r)
                    if rule is None: moved = given
                    else: r.url_rule, r.endpoint, r.view_args, r.blueprint = rule, rule.endpoint, given, rule.endpoint.rpartition(".")[0] or None
                except HTTPException as e: lost = e
                for of, fn in self._before:
                    if a is None and of in (None, r.blueprint): a = fn()
                if a is None and lost: raise lost
                if a is None: a = moved
                if a is None and r.method == "OPTIONS": a = Response("", 200, {"Allow": ", ".join(sorted(rule.methods))})
                if a is None: a = rule.view(**given)
                a = make_response(a) if a is not None else self._empty(rule.endpoint)
            except Exception as e: a = self._wrong(e, r)
            for fn in _now.late: a = fn(a) or a
            for of, fn in reversed(self._after):
                if of in (None, r.blueprint): a = fn(a)
            if _now.session is not None: _now.session._save(a)
            return a
        finally:
            for of, fn in self._ends: fn(None)
    def _empty(self, name): raise TypeError("The view function for %r did not return a valid response. The function either returned None or ended without a return statement." % name)
    def _wrong(self, e, r):
        fn = self._handler(e)
        if fn:
            a = make_response(fn(e))
            return a
        if isinstance(e, HTTPException): return e.get_response()
        self.log_exception(e)
        whole = InternalServerError(original_exception=e)
        fn = self._handler(whole)
        if fn: return make_response(fn(whole))
        if self.debug: return Response("<!doctype html>\n<html lang=en>\n<title>%s</title>\n<h1>%s</h1>\n<p>%s</p>\n<pre>%s</pre>\n" % (escape("%s: %s" % (type(e).__name__, e)), type(e).__name__, escape(e), escape(traceback.format_exc())), 500)
        return whole.get_response()
    def log_exception(self, e):
        r = _now.request
        print("[%s,%03d] ERROR in app: Exception on %s [%s]" % (time.strftime("%Y-%m-%d %H:%M:%S"), time.time() % 1 * 1000, r.path, r.method), file=sys.stderr)
        traceback.print_exc()
    def make_response(self, x): return make_response(x)
    def run(self, host=None, port=None, debug=None, load_dotenv=True, threaded=True, **options):
        if debug is not None: self.debug = bool(debug)
        host, port = host or "127.0.0.1", 5000 if port is None else int(port)
        print(" * Serving Flask app %r\n * Debug mode: %s" % (self.name, "on" if self.debug else "off"))
        try: s = _Server(self, host, port, threaded)
        except OSError as e:
            if e.errno != 98: raise
            print("Address already in use\nPort %d is in use by another program. Either identify and stop that program, or start the server with a different port." % port, file=sys.stderr)
            sys.exit(1)
        if (_log.level or 20) <= 20 and not _log.disabled:
            print("WARNING: This is a development server. Do not use it in a production deployment. Use a production WSGI server instead.", file=sys.stderr)
            if host in ("0.0.0.0", "::"): print(" * Running on all addresses (0.0.0.0)\n * Running on http://127.0.0.1:%d\n * Running on http://%s:%d" % (port, _net.about()[0], port), file=sys.stderr)
            else: print(" * Running on http://%s:%d" % (host, port), file=sys.stderr)
            print("Press CTRL+C to quit", file=sys.stderr)
        try: s.serve_forever()
        except KeyboardInterrupt: pass
        finally: s.server_close()
class _Server:
    def __init__(self, app, host, port, threaded=True):
        self.app, self.threaded, self._stop = app, threaded, False
        self.socket = socket.create_server((host, port), backlog=128)
        self.host, self.port = host, port or self.socket.getsockname()[1]
    def serve_forever(self, poll_interval=0.5):
        import select
        while not self._stop:
            if not select.select([self.socket], [], [], poll_interval)[0]: continue
            c, who = self.socket.accept()
            if self.threaded: threading.Thread(target=self._one, args=(c, who), daemon=True).start()
            else: self._one(c, who)
    def shutdown(self): self._stop = True
    def server_close(self): self.socket.close()
    def _one(self, c, who):
        try:
            first, h = _web.head(c._k, 60, True)
            w = first.split()
            if h is None or len(w) != 3: return
            n = h.get("Content-Length", type=int) or 0
            most = self.app.config["MAX_CONTENT_LENGTH"]
            if (h.get("Expect") or "").lower() == "100-continue": c.sendall(b"HTTP/1.1 100 Continue\r\n\r\n")
            if most is not None and n > most: a = RequestEntityTooLarge().get_response()
            else:
                body = b""
                if n:
                    body = _net.get(c._k, n, 60, 1)
                    if type(body) is not bytes or len(body) < n: return
                a = self.app.answer(Request(self.app, w[0], w[1], h, body, who[0]))
            if (_log.level or 20) <= 20 and not _log.disabled: print('%s - - [%s] "%s" %d -' % (who[0], time.strftime("%d/%b/%Y %H:%M:%S"), first, a.status_code), file=sys.stderr)
            out = ["HTTP/1.1 " + a.status, "Server: Werkzeug/3.1.3 Python/3.13.5", "Date: " + _web.date()] + ["%s: %s" % x for x in a.headers.items() if x[0].lower() != "content-length"]
            if a._each is None and a.status_code not in (204, 304): out.append("Content-Length: %d" % len(a._data))
            c.sendall("\r\n".join(out + ["Connection: close", "", ""]).encode("latin-1", "replace") + (a._data if a._each is None and w[0] != "HEAD" else b""))
            if a._each is not None and w[0] != "HEAD":
                for x in a._each: c.sendall(x.encode() if isinstance(x, str) else x)
        except OSError: pass
        finally: c.close()
class _Within:
    def __init__(self, app, r=None): self.app, self.r = app, r
    def __enter__(self):
        self.was = getattr(_now, "app", None), getattr(_now, "request", None)
        _now.app, _now.request, _now.g, _now.session, _now.late = self.app, self.r, _Room(), None, []
        return self
    push = __enter__
    def __exit__(self, a, b, c): _now.app, _now.request = self.was
    pop = lambda self: self.__exit__(None, None, None)
class _Tester:
    def __init__(self, app): self.app, self._jar = app, {}
    def open(self, path, method="GET", data=None, json=None, headers=None, query_string=None, follow_redirects=False, content_type=None):
        if query_string: path += "?" + (query_string if isinstance(query_string, str) else urlencode(query_string))
        h = Headers(headers)
        if content_type: h["Content-Type"] = content_type
        if self._jar: h["Cookie"] = "; ".join(["%s=%s" % x for x in self._jar.items()])
        a = self.app.answer(self.app._made(method, path, data, json, h))
        for x in a.headers.get_all("Set-Cookie") or []:
            k, _, v = x.partition(";")[0].partition("=")
            self._jar[k] = v
        return self.open(a.location, headers=headers) if follow_redirects and a.location else a
    def get(self, path, **more): return self.open(path, "GET", **more)
    def post(self, path, **more): return self.open(path, "POST", **more)
    def put(self, path, **more): return self.open(path, "PUT", **more)
    def patch(self, path, **more): return self.open(path, "PATCH", **more)
    def delete(self, path, **more): return self.open(path, "DELETE", **more)
    def head(self, path, **more): return self.open(path, "HEAD", **more)
    def __enter__(self): return self
    def __exit__(self, a, b, c): pass
# ---- What belongs to the request that is being answered in this thread
class _Room: pass
class _Current:
    def __init__(self, what): self._what = what
    def _get_current_object(self): return _at(self._what)
    def __getattr__(self, name): return getattr(_at(self._what), name)
    def __repr__(self): return repr(_at(self._what))
    def __bool__(self): return getattr(_now, self._what, None) is not None
class _G:
    def __getattr__(self, name): return getattr(_at("g"), name)
    def __setattr__(self, name, v): setattr(_at("g"), name, v)
    def __contains__(self, name): return hasattr(_at("g"), name)
    def get(self, name, otherwise=None): return getattr(_at("g"), name, otherwise)
    def pop(self, name, otherwise=None):
        v = getattr(_at("g"), name, otherwise)
        if hasattr(_at("g"), name): delattr(_at("g"), name)
        return v
    def setdefault(self, name, v):
        if name not in self: setattr(_at("g"), name, v)
        return self.get(name)
class _Session:  # a cookie that nobody can change without the secret key
    def __init__(self, app, r):
        self._app, self._all, self._changed, self.new, self.permanent = app, {}, False, True, False
        x = r.cookies.get(app.config["SESSION_COOKIE_NAME"])
        if x and app.secret_key:
            data, _, sign = x.rpartition(".")
            if sign == self._sign(data):
                self._all, self.new = _json.loads(_base64.urlsafe_b64decode(data + "=" * (-len(data) % 4)).decode()), False
    def _sign(self, data):
        import hmac
        k = self._app.secret_key
        return _base64.urlsafe_b64encode(hmac.new(k.encode() if isinstance(k, str) else k, data.encode(), "sha1").digest()).decode().rstrip("=")
    def _save(self, a):
        name = self._app.config["SESSION_COOKIE_NAME"]
        if not self._changed: return
        if not self._all: return a.delete_cookie(name)
        data = _base64.urlsafe_b64encode(_json.dumps(self._all).encode()).decode().rstrip("=")
        a.set_cookie(name, data + "." + self._sign(data), httponly=True, max_age=self._app.config["PERMANENT_SESSION_LIFETIME"] if self.permanent else None)
class _Sessions:
    def _of(self, write=False):
        if _at("request") and _now.session is None: _now.session = _Session(_now.app, _now.request)
        if write:
)py" R"py(            if not _now.app.secret_key: raise RuntimeError("The session is unavailable because no secret key was set.  Set the secret_key on the application to something unique and secret.")
            _now.session._changed = True
        return _now.session
    def __getitem__(self, k): return self._of()._all[k]
    def __setitem__(self, k, v): self._of(True)._all[k] = v
    def __delitem__(self, k): del self._of(True)._all[k]
    def __contains__(self, k): return k in self._of()._all
    def __iter__(self): return iter(self._of()._all)
    def __len__(self): return len(self._of()._all)
    def __repr__(self): return "<SecureCookieSession %r>" % self._of()._all
    def get(self, k, otherwise=None): return self._of()._all.get(k, otherwise)
    def pop(self, k, *otherwise): return self._of(True)._all.pop(k, *otherwise)
    def setdefault(self, k, v): return self._of(True)._all.setdefault(k, v)
    def update(self, *args, **named): self._of(True)._all.update(*args, **named)
    def clear(self): self._of(True)._all.clear()
    def items(self): return self._of()._all.items()
    def keys(self): return self._of()._all.keys()
    @property
    def permanent(self): return self._of().permanent
    @permanent.setter
    def permanent(self, on): self._of(True).permanent = on
    @property
    def modified(self): return self._of()._changed
    @modified.setter
    def modified(self, on): self._of(True)
request, g, session, current_app = _Current("request"), _G(), _Sessions(), _Current("app")
def has_request_context(): return getattr(_now, "request", None) is not None
def has_app_context(): return getattr(_now, "app", None) is not None
def after_this_request(fn):
    _at("late").append(fn)
    return fn
def make_response(*args):
    x = args[0] if len(args) == 1 else args if args else ""
    status = headers = None
    if isinstance(x, tuple):
        if len(x) == 3: x, status, headers = x
        elif len(x) == 2 and (isinstance(x[1], (dict, list, tuple)) or isinstance(x[1], _web.Headers)): x, headers = x
        elif len(x) == 2: x, status = x
        else: raise TypeError("The view function did not return a valid response tuple. The tuple must have the form (body, status, headers), (body, status), or (body, headers).")
    if not isinstance(x, Response):
        if isinstance(x, (str, bytes, bytearray, Markup)) or hasattr(x, "__next__"): x = Response(x)
        elif isinstance(x, (dict, list)): x = jsonify(x)
        elif isinstance(x, HTTPException): x = x.get_response()
        else: raise TypeError("The view function did not return a valid response. The return type must be a string, dict, list, tuple with headers or status, Response instance, or WSGI callable, but it was a %s." % type(x).__name__)
    if status is not None: x.status = status
    if headers: x.headers.update(headers)
    return x
def jsonify(*args, **named):
    x = named if named or not args else args[0] if len(args) == 1 else list(args)
    app = getattr(_now, "app", None)
    return Response((_json.dumps(x, indent=2, sort_keys=True) if app and app.debug else _json.dumps(x, separators=(",", ":"), sort_keys=True)) + "\n", mimetype="application/json")
def redirect(location, code=302, Response_=None):
    html = escape(location)
    return Response("<!doctype html>\n<html lang=en>\n<title>Redirecting...</title>\n<h1>Redirecting...</h1>\n<p>You should be redirected automatically to the target URL: <a href=\"%s\">%s</a>. If not, click the link.\n" % (html, html), code, {"Location": location})
def url_for(endpoint, *, _anchor=None, _method=None, _scheme=None, _external=None, **values):
    app, r = _at("app", "Working outside of application context."), getattr(_now, "request", None)
    if endpoint[:1] == ".": endpoint = (r.blueprint + endpoint if r and r.blueprint else endpoint[1:])
    for rule in app.url_map._rules:
        if rule.endpoint != endpoint: continue
        given = dict(values)
        way = rule.build(given)
        if way is None: continue
        given = {k: v for k, v in given.items() if v is not None}
        way += ("?" + urlencode(given, True) if given else "") + ("#" + quote(_anchor) if _anchor else "")
        return (r.host_url[:-1] if r else "http://localhost") + way if _external else way
    raise BuildError("Could not build url for endpoint %r%s. Did you mean %r instead?" % (endpoint, " with values %r" % sorted(values) if values else "", next(iter(app.view_functions), "static")))
class BuildError(LookupError): pass
def _page(t, context):
    app = _at("app", "Working outside of application context.")
    given = {}
    for fn in app._more: given.update(fn())
    given.update(context)
    return t.render(given)
def render_template(name, **context):
    app = _at("app", "Working outside of application context.")
    return _page(app.jinja_env.select_template(list(name)) if isinstance(name, (list, tuple)) else app.jinja_env.get_template(name), context)
def render_template_string(source, **context): return _page(_at("app", "Working outside of application context.").jinja_env.from_string(source), context)
def stream_template(name, **context): yield render_template(name, **context)
def stream_with_context(x): return x() if callable(x) else x
def copy_current_request_context(fn):
    was = _at("app"), _at("request")
    def run(*args, **named):
        with _Within(*was): return fn(*args, **named)
    return run
def send_file(path_or_file, mimetype=None, as_attachment=False, download_name=None, conditional=True, etag=True, last_modified=None, max_age=None):
    if hasattr(path_or_file, "read"): data, name = path_or_file.read(), download_name
    else:
        name = download_name or str(path_or_file).rpartition("/")[2]
        with open(path_or_file, "rb") as f: data = f.read()
    if mimetype is None:
        if name is None: raise ValueError("Unable to detect the MIME type because a filename is not available. Either set 'download_name', pass a file path instead of a file, or set 'mimetype'.")
        mimetype = mimetypes.guess_type(name)[0] or "application/octet-stream"
    if as_attachment and name is None: raise TypeError("No name provided for attachment. Either set 'download_name' or pass a file path instead of a file.")
    r = Response(data.encode() if isinstance(data, str) else data, mimetype=mimetype)
    if name: r.headers["Content-Disposition"] = "%s; filename=%s" % ("attachment" if as_attachment else "inline", name if name.replace(".", "").replace("-", "").replace("_", "").isalnum() else '"%s"' % name)
    r.headers["Cache-Control"] = "no-cache" if max_age is None else "public, max-age=%d" % max_age
    return r
def send_from_directory(directory, path, **more):
    whole = os.path.join(str(directory), path)
    if ".." in path.split("/") or path[:1] == "/" or not os.path.isfile(whole): raise NotFound()
    return send_file(whole, **more)
def flash(message, category="message"): session["_flashes"] = session.get("_flashes", []) + [[category, message]]
def get_flashed_messages(with_categories=False, category_filter=()):
    if getattr(_now, "flashes", None) is None or _now.flashes[0] is not _now.request: _now.flashes = _now.request, session.pop("_flashes") if "_flashes" in session else []
    return [(c, m) if with_categories else m for c, m in _now.flashes[1] if not category_filter or c in category_filter]
def _plain(app, status, *args): raise default_exceptions[status](*args)
import flask.json as json
)py", nullptr},
    {"flask_cors", kPi, R"py(
class CORS:
    def __init__(self, app=None, resources=None, origins="*", supports_credentials=False, **more):
        self._origins = origins if isinstance(origins, str) else ", ".join(origins)
        if app: self.init_app(app)
    def init_app(self, app, **more):
        def more_(a):
            a.headers["Access-Control-Allow-Origin"] = self._origins
            return a
        app.after_request(more_)
def cross_origin(*args, **named):
    def give(fn):
        import functools, flask
        @functools.wraps(fn)
        def view(*a, **n):
            r = flask.make_response(fn(*a, **n))
            r.headers["Access-Control-Allow-Origin"] = "*"
            return r
        return view
    return give(args[0]) if args and callable(args[0]) else give
)py", nullptr}};

}  // namespace

const std::vector<Book>& siteBooks() { return kBooks; }

}  // namespace ckt
