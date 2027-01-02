// =============================================================================
//  circuit/books_linux.cpp  -  the Linux of a Raspberry Pi: its shell
// =============================================================================
//  What answers when somebody types a command: a shell in the lab's Python. It runs
//  as a program of its own beside the others (linux.hpp), and so does everything
//  that it starts.
//
//    _bash    the shell: what a line means, pipes, loops, functions, jobs
//    _bashq   its programs of their own: python3, scripts, cmd &
//    _bashr   where a command reads from and writes to: > < 2>&1, exec 3< file
//    _bashp   how a line is read: words, quotes, operators, here-documents
//    _bashx   what is put in for $x, $(...), $((...)), * and ~; streams
//    _bashb   the commands that belong to the shell itself (cd, export, test, ...),
//             and where the others are found (books_tools.cpp)
//    _bashc   more of them: shopt, type, command, hash, mapfile, pushd, umask
//    _bashj   those of them that deal with jobs and signals: jobs, fg, bg, wait, kill, trap
//    _init    the first program (PID 1): services from unit files, cron, the journal
//    _shell   os.system(), os.popen() and subprocess: a command as a program of its own
//    _repl    python3 without a file: it asks line by line
//
//  Every command is a generator of pieces of text. One command takes what another
//  gives as it comes, and can stop it; what a command ends with is what its
//  generator returns. Nothing here is a real kernel: a command that the lab does
//  not have says so in brackets, in the lab's own words.
// =============================================================================
#include "linux.hpp"
#include "machine.hpp"

#include <algorithm>

namespace ckt {
namespace {

constexpr int kPi = Book::Pi;

const std::vector<Book> kBooks = {
    {"_bash", kPi, R"py(
import sys, os, time, json, _core, _linux
import _bashp, _bashx, _bashr, _bashq, _bashc
from _bashp import parse, Incomplete, Wrong
from _bashx import Failed, Discard, Exit, Return, Break, IO, Source, Text, Flow, Terminal, why, quote
# The shell of a Raspberry Pi. Whatever a command gives out is passed on piece by piece (every command is a generator of
# pieces of text), so that one can take what the other gives, and stop it; what a command ends with is what its generator returns.
_FAST = 0.00002  # s: what the shell does itself costs
_PYTHON, _FORE, _SLOW = _bashq.PYTHON, _bashq.FORE, _bashq.SLOW
def _gen(r):
    return hasattr(r, "send") and hasattr(r, "close")
_SUBS = [0]
_LINE = _bashr.LINE  # the line of the command that is carried out
_SIGTEXT = {1: "Hangup", 2: "Interrupt", 3: "Quit", 4: "Illegal instruction", 5: "Trace/breakpoint trap", 6: "Aborted", 7: "Bus error", 8: "Floating point exception", 9: "Killed",
            10: "User defined signal 1", 11: "Segmentation fault", 12: "User defined signal 2", 13: "Broken pipe", 14: "Alarm clock", 15: "Terminated", 16: "Stack fault", 19: "Stopped (signal)",
            20: "Stopped", 21: "Stopped (tty input)", 22: "Stopped (tty output)", 24: "CPU time limit exceeded", 25: "File size limit exceeded", 26: "Virtual timer expired",
            27: "Profiling timer expired", 29: "I/O possible", 30: "Power failure", 31: "Bad system call"}
_NOSTOP = "(the lab's shell can stop only a program that runs by itself, such as python3 ...: this goes on. Ctrl+C ends it)\n"
def _halt(sh):  # Ctrl+Z at the keys: a program that runs by itself is stopped by the system; the shell's own commands cannot be
    def hear(number, frame):
        others = [f for f in _FORE if not f[1]]
        for f in others:  # (it was stopped with the rest, and cannot stay so: the shell's own part of this line goes on)
            _linux.kill(f[0], 18)
        if others:
            sys.stderr.write("\n" + _NOSTOP)
        elif not _FORE and not sh.asking:  # (at its prompt the key does nothing at all, as in a real shell)
            sys.stderr.write("^Z\n" + _NOSTOP)
    return hear
class Shell(_bashq.Programs):  # (what it does with > and < is there)
    def __init__(self):
        self.vars, self.exported, self.fixed, self.funcs, self.params = {}, set(), set(), {}, []
        self.name, self.cwd, self.status, self.opts, self.pid = "-bash", "/home/pi", 0, set(), 0
        self.aliases, self.traps, self.jobs, self.last, self.root = {}, {}, [], 0, False
        self.born = False  # it is a part of a shell at the keys
        self.scripted = False  # it reads a script, or bash -c: what it says of a mistake names that and the line
        self.first = 1  # the line of the script at which the commands that it was given begin (a job of a script)
        self.cur, self.prev, self.halted = 0, 0, 0  # the current job, the one before it, and the one that was stopped last
        self.loose, self.ended = [], {}  # programs of which nothing is told (disown), and what those that are over have ended with
        self.thisb, self.prevb = None, None  # the command of the shell itself that runs, and the one before it (exit asks)
        self.fds, self.out0 = {}, None  # its own inputs and outputs by their numbers (3 to 9), and the stream that its own output began with
        self.both = set()  # those of them that N<>file opened
        self.scopes, self.loops, self.calm, self.spared, self.keys, self.line = [], 0, 0, False, False, 0
        self.history, self.began, self.hit, self.deep, self.books, self.group = [], time.time(), False, 0, {}, 0
        self.lined = False  # after Ctrl+C: the line behind the terminal's ^C is closed already
        self.due, self.asking, self.io = [], False, None  # signals for which something is to be done (trap), and whether it waits at its prompt
        self.doing = None  # the command that is being carried out, as it was typed: what a job is called that Ctrl+Z makes of it
        self.temps = []  # the files that stand for <(commands) and >(commands) while a command runs
        self.nested = False  # a script or bash -c that runs inside the shell that called it: it has a number of its own all the same
        self.shopts, self.fnames, self.stack = set(), [], []  # what shopt has set; the functions that are being carried out; pushd's folders
        self.hashed, self.mask = {}, 0o022  # the commands that were run by their name: [their file, how often] (hash, type); umask
        self.level, self.sources = 0, []  # how many brackets deep it is (BASH_SUBSHELL); the files that it reads, the innermost last
    def fork(self):  # a copy that may change what it likes: what stands in brackets, one side of a pipe
        if self.jobs:  # (it takes the list of jobs along as it is now)
            self.reap()
        o = Shell()
        o.vars = dict([(k, list(v) if isinstance(v, list) else v) for k, v in self.vars.items()])
        o.exported, o.fixed, o.funcs, o.params = set(self.exported), set(self.fixed), dict(self.funcs), list(self.params)
        o.name, o.cwd, o.status, o.opts, o.pid = self.name, self.cwd, self.status, set(self.opts), self.pid
        o.aliases, o.last, o.root, o.began, o.line, o.deep, o.books, o.group = dict(self.aliases), self.last, self.root, self.began, self.line, self.deep + 1, self.books, self.group
        o.nested, o.history = self.nested, self.history
        o.jobs, o.cur, o.prev = [j[:6] + [False] for j in self.jobs], self.cur, self.prev  # (the shell's jobs, to be shown: they are not its own)
        o.loose, o.ended = self.loose, self.ended
        o.fds, o.out0, o.both = dict(self.fds), self.out0, set(self.both)
        o.born = self.born or self.keys
        o.scripted = self.scripted
        o.shopts, o.fnames, o.stack, o.hashed, o.mask = set(self.shopts), list(self.fnames), list(self.stack), self.hashed, self.mask
        o.level, o.sources = self.level, list(self.sources)
        return o
    # ---- Variables
    def var(self, name):
        if name == "RANDOM":
            import random
            return str(random.randrange(32768))
        if name == "SECONDS":  # (bash counts the clock's whole seconds, so this can be one more than the time that has passed)
            return str(int(time.time()) - int(self.began))
        if name == "LINENO":
            return str(self.line)
        if name in ("COLUMNS", "LINES") and name not in self.vars:  # (what the terminal shows, as bash notes it after every command)
            return str(_linux.window()[0 if name == "COLUMNS" else 1])
        if name == "PWD":
            return self.cwd
        if name == "FUNCNAME":  # the functions that are being carried out, the innermost first; a script adds "main"
            return (self.fnames[::-1] + (["main"] if self.scripted else [])) if self.fnames else None
        if name == "DIRSTACK":
            return [self.cwd] + self.stack
        if name == "BASH_SUBSHELL":
            return str(self.level)
        if name == "BASHPID":
            return str(_linux.me()[0])
        if name == "BASH_SOURCE":  # the files that are being read: one for every function that is being carried out, then the innermost first
            return ([self.sources[-1] if self.sources else "main"] * len(self.fnames) + self.sources[::-1]) or None
        if name in ("SHELLOPTS", "BASHOPTS"):
            import _bashc
            return ":".join([n for n, l in _bashc.SETO if _bashc.seto(self, n)] if name == "SHELLOPTS" else [n for n in _bashc.SHOPT if n in self.shopts])
        return self.vars.get(name)
    def set(self, name, value):
        if name in self.fixed:
            raise Failed(name + ": readonly variable")
        if name == "SECONDS":  # it counts on from the number that it is given
            text = value.strip() if isinstance(value, str) else ""
            self.began = int(time.time()) - (int(text) if text.lstrip("+-").isdigit() and len(text) - len(text.lstrip("+-")) < 2 else 0)
            return
        self.vars[name] = value
        if "a" in self.opts:
            self.exported.add(name)
    def set_at(self, name, k, value):
        v = self.vars.get(name)
        v = list(v) if isinstance(v, list) else ([] if v is None else [v])
        if k < 0:
            k += len(v)
        while len(v) <= k:
            v.append(None)  # (a place without a value)
        v[k] = value
        self.set(name, v)
    def unset(self, name):
        if name in self.fixed:
            raise Failed("unset: " + name + ": cannot unset: readonly variable")
        self.vars.pop(name, None)
        self.exported.discard(name)
        if name in self.whole():  # (what it was declared as goes with it)
            self.vars[" whole"] = tuple([n for n in self.whole() if n != name])
    def environ(self, more=None):  # what a program that is started is given
        out = []
        for k in sorted(self.exported):
            v = self.vars.get(k)
            if v is not None and not isinstance(v, list) and not (more and k in more):
                out.append(k + "=" + v)
        for k in (more or {}):
            out.append(k + "=" + more[k])
        return out
)py" R"py(    def inner(self, text):  # the parts of a text in which $name and $(...) count, as between double quotes
        return _bashp.Lexer(text).parts("", 2)
    # ---- Files
    def path(self, name):
        if name == "":
            return self.cwd
        return os.path.normpath(name if name.startswith("/") else self.cwd.rstrip("/") + "/" + name)
    def shown(self, path):  # a folder as the prompt names it
        home = "/root" if self.root else "/home/pi"
        return "~" + path[len(home):] if path == home or path.startswith(home + "/") else path
    def slurp(self, path):
        f = open(path)
        try:
            return f.read()
        finally:
            f.close()
    def sink(self, target, append, io=None):  # the stream that adds to this file
        if target == "/dev/null":
            return -1
        if target in ("/dev/tty", "/dev/console"):  # (the terminal)
            return 0
        if io is not None and (target in ("/dev/stdout", "/dev/stderr") or (target.startswith("/dev/fd/") and target[8:].isdigit())):
            return self.same(1 if target == "/dev/stdout" else 2 if target == "/dev/stderr" else int(target[8:]), io, "w")[1]
        path = self.path(target)
        if os.path.isdir(path):
            raise Failed(target + ": Is a directory")
        if not os.path.isdir(os.path.dirname(path) or "/"):
            raise Failed(target + ": No such file or directory")
        try:
            open(path, "a" if append else "w").close()
        except OSError as e:
            raise Failed(target + ": " + why(e))
        return _linux.file(path)
    # ---- Carrying out
    def run(self, node, io):
        if self.mask != _bashc.MASK[0]:  # (umask: every shell has its own, and several of them take turns in one program)
            _bashc.MASK[0] = self.mask
            os.umask(self.mask)
        mark = len(self.temps)
        try:
            status = yield from getattr(self, "do_" + node[0])(node, io)
            for name, text in self.temps[mark:]:  # >(commands): now they are given what was written for them
                if text is not None:
                    yield from self.drain(text, name, io)
        finally:
            while len(self.temps) > mark:
                try:
                    os.remove(self.temps.pop()[0])
                except OSError:
                    pass
        self.status = status
        if node[0] in ("simple", "arith", "cond"):
            self.vars["PIPESTATUS"] = [str(status)]
        return status
    def title(self):  # what a script calls itself when it says that something is wrong: the file that it reads just now
        return self.sources[-1] if self.scripted and self.sources else self.name
    def table(self):  # the words that stand for others (alias): they count at the keys, and where a script has asked for them
        return self.aliases if self.keys or "expand_aliases" in self.shopts else None
    def lines(self, text, io, first=1, flat=False, what=""):  # a text of commands. Each line is read when those before it are done, as
        # bash does it: so an alias counts from the next line on, and a line that cannot be read ends the text there. After a word that
        # could not be worked out, what is left of its line is not carried out, and the next line is. what: "eval", "-c", the file.
        p = _bashp.Parser(text, first, flat, self.table())
        status = self.status
        while True:
            try:
                tree = p.one()
            except (Incomplete, Wrong) as e:
                status = self.status = self.misread(e, p, io, what)
                break
            if tree is None:
                break
            try:
                status = yield from self.run(tree, io)
            except Discard as d:
                status = self.status = d.status
                self.vars["PIPESTATUS"] = [str(status)]
                if d.ends and self.scripted:  # (${x:?}, a name without a value under set -u: a script ends there)
                    raise Exit(status)
        return status
    def misread(self, e, p, io, what):  # a text that cannot be read: what bash says of it. Gives 2.
        s = p.lex.s
        if isinstance(e, Incomplete):
            end = p.first if p.flat else p.first + s.count("\n") + (0 if s.endswith("\n") else 1)
            rows = [(end, "syntax error: unexpected end of file")]
            if e.what:
                rows = [(end if p.flat or e.at < 0 else p.first + s.count("\n", 0, e.at), "unexpected EOF while looking for matching `%s'" % e.what)] + rows
        else:
            line = e.line if e.line or p.flat else p.first + s.count("\n", 0, min(p.lex.i, len(s)))
            rows = [(line, e.text)] + ([(line, "`" + e.source + "'")] if e.source is not None else [])
        for line, text in rows:
            if not self.scripted and what in ("", "eval"):  # it reads what was typed: bash names neither a line nor what stands in it
                if not text.startswith("`"):
                    io.err("-bash: " + text + "\n")
            else:
                io.err(("-bash: " if not self.scripted else self.title() + ": ") + (what + ": " if what else "") + "line %d: " % line + text + "\n")
        return 2
    def told(self, e, io, lead=""):  # says what has failed; if that was a word that could not be worked out, the line is given up
        io.err("-bash: " + lead + e.text + "\n")
        if e.word:
            raise Discard(1, e.ends)
        return e.status
    def do_timed(self, node, io):  # time PIPELINE: how long it takes, told where the shell tells its own mistakes
        t0, status = _linux.now(), 0
        w0 = sum(_linux.spent())
        try:
            if node[1] is not None:
                status = yield from self.run(node[1], io)
        except KeyboardInterrupt:
            self.fresh()
            raise
        finally:
            d, form = _linux.now() - t0, self.var("TIMEFORMAT")
            # What the processor did meanwhile for the shell and for the programs that it started and that have ended. (The lab does not tell
            # the system's share of that from a program's own: all of it is "user".)
            user, system = max(0.0, sum(_linux.spent()) - w0), 0.0
            if node[2]:
                io.err("real %.2f\nuser %.2f\nsys %.2f\n" % (d, user, system))
            elif isinstance(form, str):  # (TIMEFORMAT says how; if it is empty, nothing is told)
                import _bashc
                if form != "":
                    io.err(_bashc.timed(form, d, user, system) + "\n")
            else:
                io.err("\nreal\t%dm%.3fs\nuser\t%dm%.3fs\nsys\t0m%.3fs\n" % (int(d // 60), d % 60, int(user // 60), user % 60, system))
        return status
    def fresh(self):  # Ctrl+C has ended what ran: the terminal has shown ^C, and the shell that sits at it begins a new line, once
        if self.keys and not self.lined:
            sys.stdout.write("\n")
        self.lined = True
    def do_list(self, node, io):
        status = self.status
        for item, behind, source in node[1]:
            if behind:
                self.start(item, source, io)
                status = self.status = 0
                continue
            self.spared = False
            self.doing = source
            try:
                status = yield from self.run(item, io)
            except KeyboardInterrupt:  # Ctrl+C, and something was to be done then (trap ... INT): that, and on with what comes next
                if not self.traps.get("INT"):
                    raise
                self.status = 130
                self.fresh()
                self.lined = False
                yield from self.trapped("INT", io)
                status = self.status
            while self.due:
                yield from self.trapped(self.due.pop(0), io)
            if status != 0 and "e" in self.opts and self.calm == 0 and not self.spared:
                raise Exit(status)
        return status
    def do_andor(self, node, io):
        rest = node[2]
        self.calm += 1
        try:
            status = yield from self.run(node[1], io)
        finally:
            self.calm -= 1
        ran = -1
        for k, pair in enumerate(rest):
            if (pair[0] == "&&") != (status == 0):
                continue
            final = k == len(rest) - 1
            self.calm += 0 if final else 1
            try:
                status = yield from self.run(pair[1], io)
            finally:
                self.calm -= 0 if final else 1
            ran = k
        self.spared = ran != len(rest) - 1
        return status
    def do_pipe(self, node, io):
        cmds, negate, both = node[1], node[2], node[3]
        if len(cmds) == 1:
            self.calm += 1
            try:
                status = yield from self.run(cmds[0], io)
            finally:
                self.calm -= 1
        else:
            src, flows, last = io.inp, [], None
            for k, cmd in enumerate(cmds):
                sub = self.fork()
                sub.level += 0 if cmd[0] == "simple" else 1  # (bash counts one up where a part of a pipeline is more than a command)
                final = k == len(cmds) - 1
                joins = not final and both[k]  # |& : what it says of mistakes goes the same way
                waiting = []
                one = IO(src, io.out if final else None, (sub.through(waiting.append) if joins else io.err), (None if joins else io.errfd), joins or (final and io.joined))
                gen = sub.stage(cmd, one, waiting)
                if final:
                    last = gen
                else:
                    src = Flow(gen, self.root)
                    flows.append(src)
            try:
                status = yield from last
                for f in flows:
                    f.finish()
            finally:
                for f in flows:
                    f.close()
            self.vars["PIPESTATUS"] = [str(f.status or 0) for f in flows] + [str(status)]  # what each of them ended with
            self.tell(io)
            if "pipefail" in self.opts:
                for f in flows:
                    status = f.status if f.status and status == 0 else status
        if negate:
            status = 0 if status else 1
            self.spared = True
        return status
)py" R"py(    def stage(self, cmd, io, waiting):  # one side of a pipe: nothing that it changes stays
        try:
            gen = self.run(cmd, io)
            while True:
                try:
                    chunk = next(gen)
                except StopIteration as e:
                    status = e.value or 0
                    break
                for t in waiting:
                    yield t
                del waiting[:]
                yield chunk
        except (Exit, Discard) as e:
            status = e.status
        except Return as e:
            status = e.status
        except Break:
            status = 0
        for t in waiting:
            yield t
        del waiting[:]
        return status
    def do_simple(self, node, io):
        assigns, words, redirs = node[1], node[2], node[3]
        if node[4]:
            _LINE[0] = self.line = node[4]
        self.caught = 0
        try:
            argv = _bashx.fields(self, words, io) if words else []
            sets = []
            for name, index, adds, rest, many in assigns:
                if many:
                    value = _bashx.fields(self, rest, io)
                else:
                    value = _bashx.text(self, rest, io, True)
                sets.append((name, index, adds, value))
            if not argv:
                for s in sets:
                    self.assign(s[0], s[1], s[2], s[3])
        except Failed as e:  # (a word that cannot be worked out, a name that must not change: bash leaves the rest of the line as well)
            io.err("-bash: " + e.text + "\n")
            raise Discard(1, e.ends)
        if "x" in self.opts:
            io.err("+ " + " ".join([s[0] + "=" + quote(s[3] if not isinstance(s[3], list) else "(" + " ".join(s[3]) + ")") for s in sets] + [quote(a) for a in argv]) + "\n")
        if not argv:
            status = self.caught
            if redirs:
                status = yield from self.redirect(redirs, io, self.nothing)
            self.vars["_"] = ""
            return status
        if argv[0] == "exec" and redirs and not [a for a in argv[1:] if a not in ("-a", "-l", "-c")]:  # exec > file: what it turns stays turned
            return self.lasting(redirs, io)
        status = yield from self.redirect(redirs, io, lambda below: self.call(argv, below, sets))
        self.vars["_"] = argv[-1]  # ($_: the last word of the command before)
        return status
    def nothing(self, io):
        if False:
            yield ""
        return 0
    def assign(self, name, index, adds, value):
        if index is not None:
            k = _bashx.place(self, index)
            if adds:
                old = _bashx.lookup(self, name, index) or ""
                value = old + value
            self.set_at(name, k, value)
            return
        whole = isinstance(value, str) and name in self.whole()
        if whole:  # (declare -i: what it is given is worked out as a sum)
            value = str(_bashx.Sum(self, value).value()) if value.strip() != "" else "0"
        if adds:
            old = self.vars.get(name)
            if isinstance(value, list):
                value = (old if isinstance(old, list) else ([] if old is None else [old])) + value
            elif isinstance(old, list):
                value = old + [value]
            elif whole:
                value = str((int(old) if old is not None and old.lstrip("-").isdigit() else 0) + int(value))
            else:
                value = (old or "") + value
        self.set(name, value)
        if name == "PATH" or name in self.exported:
            _linux.env(name, value if not isinstance(value, list) else None)
    def whole(self):  # the names that were declared as numbers
        return self.vars.get(" whole", ())
    def call(self, argv, io, sets=None, plain=False):  # a command by its words; plain: the file of that name and no function, as when it is named by its path
        name = argv[0]
        held = None
        import _bashb
        pure = not plain and name in _bashb._PURE and name not in self.funcs
        self.prevb, self.thisb = self.thisb, (name if pure else None)
        if sets:  # NAME=value before a command counts for that command alone
            held = []
            for s in sets:
                held.append((s[0], self.vars.get(s[0]), s[0] in self.exported))
                try:
                    self.assign(s[0], s[1], s[2], s[3])
                except Failed as e:  # (a name that must not change: bash says so, and carries the command out all the same)
                    io.err("-bash: " + e.text + "\n")
                    held.pop()
                    continue
                self.exported.add(s[0])
        try:
            if name in self.funcs and not plain:
                status = yield from self.function(name, argv, io)
                return status
            fn = self.tool(name)
            if not pure and not plain and "/" not in name and (fn is not None or name in _PYTHON):  # (a file of its own on a real Raspberry Pi: the shell notes where it found it)
                place = _bashb.where(self, name)
                if place is not None:
                    self.hashed[name] = [place, self.hashed.get(name, [place, 0])[1] + 1]
            if fn is not None:
                _linux.costs(_FAST if fn[1] and not plain else _SLOW)
                r = fn[0](self, argv, io)
                if _gen(r):
                    r = yield from r
                elif isinstance(r, tuple):
                    if r[1]:
                        yield r[1]
                    r = r[0]
                if not pure:
                    self.tell(io)
                return r or 0
            if name in _PYTHON:
                status = yield from self.python(argv, io)
                self.tell(io)
                return status
            status = yield from self.file(argv, io)
            self.tell(io)
            return status
        finally:
            if held is not None:
                for k, old, was in held:
                    if old is None:
                        self.vars.pop(k, None)
                    else:
                        self.vars[k] = old
                    if not was:
                        self.exported.discard(k)
    def tool(self, name):  # (its function, is it a part of the shell itself?), or None
        import _bashb
        fn = _bashb.TABLE.get(name)
        if fn is not None:
            return fn, True
        book = _bashb.TOOLS.get(name)
        if book is None:
            return None
        if book not in self.books:
            try:
                self.books[book] = __import__(book)
            except ImportError:
                return None
        fn = self.books[book].TABLE.get(name)
        return None if fn is None else (fn, False)
    def function(self, name, argv, io):
        if self.deep > 60:
            io.err("-bash: " + name + ": maximum function nesting level exceeded (60)\n")
            return 1
        was, self.params = self.params, argv[1:]
        self.scopes.append({})
        self.deep += 1
        self.fnames.append(name)
        try:
            status = yield from self.run(self.funcs[name][0], io)
        except Return as r:
            status = r.status
        finally:
            self.deep -= 1
            self.fnames.pop()
            for k, old in self.scopes.pop().items():
                if old is None:
                    self.vars.pop(k, None)
                else:
                    self.vars[k] = old
            self.params = was
        return status
    def do_func(self, node, io):
        self.funcs[node[1]] = (node[2], node[3])
        if False:
            yield ""
        return 0
    def do_sub(self, node, io):
        sub = self.fork()
        sub.level += 1
        try:
            status = yield from sub.redirect(node[2], io, lambda below: sub.own(below, lambda mine: sub.run(node[1], mine)))
        except (Exit, Discard) as e:
            status = e.status
        if sub.traps.get("EXIT"):  # (what it wanted to be done at its end)
            sub.status = status
            yield from sub.redirect(node[2], io, lambda below: sub.trapped("EXIT", below))
        self.tell(io)
        return status
    def do_group(self, node, io):
        status = yield from self.redirect(node[2], io, lambda below: self.run(node[1], below))
        return status
    def test(self, node, io):  # a list that is asked whether it goes well
        self.calm += 1
        try:
            status = yield from self.run(node, io)
        finally:
            self.calm -= 1
        return status
    def do_if(self, node, io):
        status = yield from self.redirect(node[3], io, lambda below: self.branch(node, below))
        return status
    def branch(self, node, io):
        for cond, body in node[1]:
            status = yield from self.test(cond, io)
            if status == 0:
                status = yield from self.run(body, io)
                return status
        if node[2] is not None:
            status = yield from self.run(node[2], io)
            return status
        return 0
)py" R"py(    def rounds(self, body, io, nxt):  # a loop: nxt() says whether there is one more round
        status, n = 0, 0
        self.loops += 1
        try:
            while True:
                go = yield from nxt()
                if not go:
                    break
                n += 1
                if n % 64 == 0:
                    _linux.costs(_FAST)
                try:
                    status = yield from self.run(body, io)
                except Break as b:
                    if b.levels > 1:
                        raise Break(b.levels - 1, b.again)
                    if not b.again:
                        break
        finally:
            self.loops -= 1
        return status
    def do_loop(self, node, io):
        def nxt():
            status = yield from self.test(node[2], below[0])
            return (status != 0) if node[1] else (status == 0)
        below = [io]
        def inner(b):
            below[0] = b
            return self.rounds(node[3], b, nxt)
        status = yield from self.redirect(node[4], io, inner)
        return status
    def do_for(self, node, io):
        if node[5]:
            _LINE[0] = self.line = node[5]
        try:
            values = list(self.params) if node[2] is None else _bashx.fields(self, node[2], io)
        except Failed as e:
            return self.told(e, io)
        at = [0]
        def nxt():
            if False:
                yield ""
            if at[0] >= len(values):
                return False
            self.set(node[1], values[at[0]])
            at[0] += 1
            return True
        try:
            status = yield from self.redirect(node[4], io, lambda below: self.rounds(node[3], below, nxt))
        except Failed as e:  # (the name that counts must not change)
            io.err("-bash: " + e.text + "\n")
            status = 1
        return status
    def do_cfor(self, node, io):
        three, first = node[1], [True]
        def nxt():
            if False:
                yield ""
            if first[0]:
                first[0] = False
                self.sum(three[0], io)
            else:
                self.sum(three[2], io)
            return three[1].strip() == "" or self.sum(three[1], io) != 0
        try:
            status = yield from self.redirect(node[3], io, lambda below: self.rounds(node[2], below, nxt))
        except Failed as e:
            self.told(e, io, "" if e.word or e.text.endswith(": readonly variable") else "((: ")
            status = 1
        return status
    def sum(self, text, io):
        return _bashx.Sum(self, _bashx.text(self, self.inner(text), io)).value()
    def do_arith(self, node, io):
        if node[3]:
            _LINE[0] = self.line = node[3]
        if False:
            yield ""
        try:
            return 0 if self.sum(node[1], io) != 0 else 1
        except Failed as e:
            self.told(e, io, "" if e.word or e.text.endswith(": readonly variable") else "((: ")
            return 1
    def do_case(self, node, io):
        status = yield from self.redirect(node[3], io, lambda below: self.arms(node, below))
        return status
    def arms(self, node, io):
        if node[4]:
            _LINE[0] = self.line = node[4]
        status, falls = 0, False
        try:
            subject = _bashx.text(self, node[1], io)
            for pats, body, how in node[2]:
                if not falls and not [p for p in pats if _bashx.matches(_bashx.pattern(self, p, io), subject, "nocasematch" in self.shopts)]:
                    continue
                status = 0
                if body[1]:
                    status = yield from self.run(body, io)
                if how == ";;":
                    break
                falls = how == ";&"  # ;& the next one is carried out as well; ;;& the next one that fits
        except Failed as e:
            return self.told(e, io)
        return status
    def do_cond(self, node, io):
        if node[3]:
            _LINE[0] = self.line = node[3]
        if False:
            yield ""
        import _bashb
        try:
            return 0 if _bashb.Cond(self, node[1], io).value() else 1
        except Failed as e:
            self.told(e, io)
            return 2
    def gather(self, text, io, tree=None):  # all that these commands give out; tree: they have been read already
        if tree is None:
            try:
                tree = parse(text, 0, True, self.table())  # (bash counts all of it as the line of the command that it stands in)
            except Incomplete:
                raise Failed("command substitution: unexpected end of file")
            except Wrong as e:
                raise Failed("command substitution: " + e.text)
        one = tree[1][0][0] if len(tree[1]) == 1 else None
        if one is not None and one[0] == "simple" and not one[1] and not one[2] and len(one[3]) == 1 and one[3][0][:2] == (None, "<"):
            name = _bashx.text(self, one[3][0][2], io)  # $(< file): what is in the file
            try:
                data, self.caught = self.slurp(self.path(name)), 0
            except (OSError, UnicodeDecodeError) as e:
                io.err("-bash: %s: %s\n" % (name, why(e)))
                data, self.caught = "", 1
            self.status = self.caught
            return data
        sub = self.fork()
        sub.level += 1
        out = []
        try:
            for piece in sub.run(tree, IO(io.inp, None, io.err, io.errfd)):
                out.append(piece)
        except (Exit, Discard) as e:
            sub.status = e.status
        self.caught = self.status = sub.status
        return "".join(out)
    def capture(self, text, io, tree=None):  # $(...): that, without the ends of lines at its end
        return self.gather(text, io, tree).rstrip("\n")
    def psub(self, text, way, io):  # <(commands): the name of a file with what they give out; >(commands): of one whose text they are given afterwards
        _SUBS[0] += 1
        name = "/tmp/sh-np.%d.%d" % (self.pid, _SUBS[0])
        was = (self.status, self.caught)
        data = self.gather(text, io) if way == "<" else ""
        self.status, self.caught = was
        try:
            with open(name, "w") as f:
                f.write(data)
        except OSError as e:
            raise Failed(name + ": " + why(e))
        self.temps.append((name, text if way == ">" else None))
        return name
    def drain(self, text, name, io):
        try:
            tree, data = parse(text, max(1, _LINE[0]), False, self.table()), self.slurp(name)
        except (Incomplete, Wrong, OSError, UnicodeDecodeError):
            return
        try:
            yield from self.fork().run(tree, IO(Text(data), io.out, io.err, io.errfd))
        except (Exit, Discard):
            pass
    # ---- Jobs: [number, its program, what was typed, what it ended with, the signal that stopped it, has the shell told of that?, is it this shell's own?]
    # Which job is the current one (+) and which the one before it (-) is chosen as bash chooses them.
    def job(self, n):
        for j in self.jobs:
            if j[0] == n:
                return j
        return None
    def newest(self, below, halted):  # the number of the newest job before this one that is stopped (or: that runs); 0: there is none
        best = 0
        for j in self.jobs:
            if best < j[0] < below and j[3] is None and bool(j[4]) == halted:
                best = j[0]
        return best
    def current(self, n):  # this job is the current one from now on
        if self.cur != n:
            self.prev, self.cur = self.cur, n
        p, c = self.job(self.prev), self.job(self.cur)
        if self.prev != self.cur and p is not None and p[3] is None and p[4]:  # the one before it: the old current one, if it is stopped
            return
        if c is not None and c[3] is None and c[4] and self.newest(self.cur, True):  # or the newest stopped one that is older
            self.prev = self.newest(self.cur, True)
            return
        runs = c is not None and c[3] is None and not c[4]
        self.prev = self.newest(self.cur if runs else 1 << 30, False) or self.cur  # or the newest one that runs
    def settle(self):  # the current job is chosen anew: a stopped one before one that runs, the newest first
        c, p = self.job(self.cur), self.job(self.prev)
        if c is not None and c[3] is None and c[4]:
            n = self.cur
        elif p is not None and p[3] is None and p[4]:
            n = self.prev
        else:
            n = self.newest(1 << 30, True) or self.newest(1 << 30, False)
        if n:
            self.current(n)
        else:
            self.cur = self.prev = 0
    def state(self, j, long=False):
        if j[3] is None and j[4]:
            return _SIGTEXT.get(j[4], "Stopped") if long else "Stopped"
        if j[3] is None:
            return "Running"
        return (_SIGTEXT.get(j[3] - 128) if 128 < j[3] < 160 else None) or ("Done" if j[3] == 0 else "Exit %d" % j[3])
)py" R"py(    def mark(self, j):
        return "+" if j[0] == self.cur else "-" if j[0] == self.prev else " "
    def row(self, j, long=False):  # as jobs shows it
        text = j[2] + (" &" if j[3] is None and not j[4] else "")
        if long:
            return "[%d]%s %5d %-24s%s\n" % (j[0], self.mark(j), j[1], self.state(j, True), text)
        return "[%d]%s  %-24s%s\n" % (j[0], self.mark(j), self.state(j), text)
    def ask(self, pid, block=False):  # what the system says of a program of this shell: None (it runs), below 0 (stopped by this signal), or what it ended with
        if pid in self.ended:
            return self.ended[pid]
        r = _linux.wait(pid, block, True)
        if r is not None and r >= 0:  # (kept: wait $! may ask for it much later)
            self.ended[pid] = r
            if len(self.ended) > 64:
                del self.ended[min(list(self.ended.keys()))]
        return r
    def seen(self, j, r):  # what has become of a job
        if r is None:
            if j[4] and not _linux.stopped(j[1]):  # somebody has let it go on
                j[4] = 0
                if self.job(self.halted) is not None:
                    self.current(self.halted)
                else:
                    self.settle()
        elif r < 0:
            j[4], j[5], self.halted = -r, False, j[0]
            self.current(j[0])
        else:
            j[3], j[4], j[5] = r, 0, False
            if self.halted == j[0]:
                self.halted = 0
    def reap(self):  # what has become of its jobs in the meantime
        for j in self.jobs:
            if j[3] is None and j[6]:
                try:
                    self.seen(j, self.ask(j[1]))
                except ChildProcessError:  # (nobody knows it any more)
                    self.seen(j, 0)
        for pid in list(self.loose):  # those that it has let go (disown), and those of its parts: nothing is told of them
            try:
                r = self.ask(pid)
            except ChildProcessError:
                r = 0
            if r is not None and r >= 0:
                self.loose.remove(pid)
    def sweep(self):  # those that are over, and of which it has told, leave the list
        for j in list(self.jobs):
            if j[3] is not None and j[5]:
                self.jobs.remove(j)
                if j[0] in (self.cur, self.prev):
                    self.settle()
    # A shell at the keys tells what has become of its jobs: before its prompt, and after every program that it has waited for.
    # own: a command of the shell itself tells it (wait), and so it goes where that command's mistakes go (wait 2> /dev/null).
    def tell(self, io, own=False):
        if not self.jobs and not self.loose:
            return
        self.reap()
        if not self.keys:
            over = [j for j in self.jobs if j[3] is not None]
            if len(self.jobs) > 64 and over:  # (a script that never asks: the oldest is forgotten)
                self.jobs.remove(over[0])
            return
        say = io.err if own else (self.io or io).err
        for j in sorted(self.jobs, key=lambda x: x[0]):
            if j[6] and not j[5] and (j[3] is not None or j[4]):
                say(("" if j[3] is not None else "\n") + self.row(j))
                j[5] = True
        self.sweep()
    def parks(self, pid, text, sig):  # a program at the keys was stopped (Ctrl+Z): it stays, as a job, and the shell is back. Gives what the command ends with.
        _linux.group(pid, 0)  # (a group of its own: what is typed for the shell from now on is not for it)
        found = [j for j in self.jobs if j[1] == pid]
        j = found[0] if found else [max([x[0] for x in self.jobs] + [0]) + 1, pid, text, None, sig, False, True]
        if not found:
            self.jobs.append(j)
        self.seen(j, -sig)
        return 128 + sig
    # ---- At the keys
    def prompt(self):
        return "%s@%s:%s%s " % ("root" if self.root else "pi", self.var("HOSTNAME") or "raspberrypi", self.shown(self.cwd), "#" if self.root else " $")
    def play(self, text, io, name="-bash", first=1, what=""):  # carries out what was typed, or given to it; what it gives out goes to the shell's own output
        return self.pour(self.lines(text, io, first, False, what), io, name)
    def only(self, argv, io):  # one command by its words, as another program has asked for it: nothing of them is expanded
        self.status = yield from self.call(argv, io)
    def pour(self, gen, io, name):  # what it gives out goes to the shell's own output
        try:
            for chunk in gen:
                if io.out is None or io.out == self.out0:
                    sys.stdout.write(chunk)
                elif io.out != -1:  # (exec > file)
                    _linux.write(io.out, chunk)
        except KeyboardInterrupt:  # (the terminal has shown ^C; what ran has died of it, and the shell begins a new line)
            gen.close()
            self.status, self.hit = 130, False
            self.fresh()
            self.lined = False
        except Break:
            pass
        except Return as r:
            io.err(name + ": return: can only `return' from a function or sourced script\n")
            self.status = 1
        except Failed as e:
            io.err(name + ": " + e.text + "\n")
            self.status = e.status
        except Discard as d:
            self.status = d.status
        except (Exit, SystemExit):
            raise
        except Exception as e:  # a fault of the shell itself must not end it
            io.err("(the lab's shell has made a mistake of its own here: %s: %s)\n" % (type(e).__name__, e))
            self.status = 1
        return self.status
    def interact(self, io):
        while True:
            self.tell(io)
            sys.stdout.write(self.var("PS1") if self.var("PS1") is not None and "\\" not in self.var("PS1") else self.prompt())
            try:
                self.asking = True
                try:
                    text = _core.typed()
                finally:
                    self.asking = False
                if text == "":
                    sys.stdout.write("logout\n" if self.name == "-bash" else "exit\n")
                    self.prevb, self.thisb = self.thisb, "exit"  # (the key is as good as the word)
                    if self.halts(io):
                        continue
                    return self.status
                while True:
                    try:
                        parse(text, 1, False, self.table())
                        break
                    except Incomplete:
                        sys.stdout.write("> ")
                        more = _core.typed()
                        if more == "":
                            break
                        text += more
                    except Wrong:
                        break
            except KeyboardInterrupt:
                self.status = 130
                self.fresh()
                self.lined = False
                if self.traps.get("INT"):
                    self.pour(self.trapped("INT", io), io, "-bash")
                continue
            if text.strip() == "":
                continue
            self.history.append(text.rstrip("\n"))
            _linux.costs(_FAST)
            self.play(text, io)
def main():
    import _bashb
    sh = Shell()
    argv, me = _core.argv(), _linux.me()
    sh.pid, sh.group = me[0], me[2]
    state, source, words = None, None, None
    for kv in me[3]:
        k, v = kv.split("=", 1)
        if k == "\x01state":
            state = v
            _linux.env(k, None)
        elif k == "\x01source":  # what the shell that made this copy of itself has given it to do
            source = v
            _linux.env(k, None)
        elif k == "\x01argv":  # one command, by its words
            words = json.loads(v)
            _linux.env(k, None)
        else:
            sh.vars[k] = v
            sh.exported.add(k)
    _bashb.begin(sh, state)
    io = IO(Terminal(), me[4][1], sh.through(sys.stderr.write), me[4][2])
    sh.out0 = me[4][1]
    sh.io = io
    status = 0
    try:
        if source is not None:
            status = sh.play(source, io, "bash", sh.first)
        elif words is not None:
            sh.name = words[0]
            status = sh.pour(sh.only(words, io), io, words[0])
        elif argv[0].startswith("-") or len(argv) == 1:
            sh.keys, sh.shopts = True, set(_bashc.KEYS)
            import signal
            signal.signal(15, signal.SIG_IGN)  # (a shell at the keys does not end when it is asked to: only kill -9 or -HUP ends it)
            signal.signal(3, signal.SIG_IGN)
            signal.signal(20, _halt(sh))
            _bashb.welcome(sh, io)
            status = sh.interact(io)
        elif argv[1] == "-c":
            sh.name, sh.scripted = argv[3] if len(argv) > 3 else "bash", True
            sh.params = argv[4:]
            status = sh.play(argv[2] if len(argv) > 2 else "", io, "bash", 1, "-c")
        else:
            sh.name, sh.scripted = argv[1], True
            try:
                text = sh.slurp(sh.path(argv[1]))
            except (OSError, UnicodeDecodeError) as e:
                sys.stderr.write("bash: %s: %s\n" % (argv[1], why(e)))
                sys.exit(127)
            sh.params = argv[2:]
            status = sh.play(text, io, argv[1])
    except Exit as e:
        status = e.status
    sh.leave(io)
    sys.exit(status)
)py", nullptr},
    {"_bashq", kPi, R"py(
import sys, os, time, json, _core, _linux
import _bashp, _bashx, _bashr
from _bashp import parse, Incomplete, Wrong
from _bashx import Failed, Discard, Exit, Return, Break, IO, Source, Text, Flow, Terminal, why, quote
# The shell's programs of their own: python3, scripts, whatever lies in a file, and what runs beside the shell (cmd &).
PYTHON = _PYTHON = ("python3", "python", "python3.13", "/usr/bin/python3", "/usr/bin/python", "/bin/python3")
SLOW = _SLOW = 0.002  # s: what a program that has to be started costs before it runs
_OWN = ("-m", "-V", "-VV", "--version", "-h", "--help", "-?", "-i")  # what the shell answers itself when python3 is asked for it
def _asks(argv):  # (where its options end, and what stands there: -c, -m, a file, None)
    k = 1
    while k < len(argv) and ((len(argv[k]) == 2 and argv[k][0] == "-" and argv[k][1] in "uBOEsSIqP") or argv[k] in ("-W", "-X")):
        k += 2 if argv[k] in ("-W", "-X") else 1
    return k, (argv[k] if k < len(argv) else None)
_PYHELP = ("usage: python3 [option] ... [-c cmd | -m mod | file | -] [arg] ...\nOptions (and corresponding environment variables):\n"
           "-c cmd : program passed in as string (terminates option list)\n-m mod : run library module as a script (terminates option list)\n"
           "-q     : don't print version and copyright messages on interactive startup\n-V     : print the Python version number and exit (also --version)\n"
           "file   : program read from script file\n-      : program read from stdin (default; interactive mode if a tty)\n"
           "arg ...: arguments passed to program in sys.argv[1:]\n(these are the options that the lab's Python has; -u -B -O -E -s -S -I are taken and change nothing)\n")
_MODS = {  # python3 -m NAME: the libraries that can be run as programs
    "json.tool": "import sys, json\na = [x for x in sys.argv[1:] if not x.startswith('-')]\ntry:\n    t = open(a[0]).read() if a else sys.stdin.read()\n"
                 "except OSError as e:\n    raise SystemExit('usage: python -m json.tool [-h] [--sort-keys] [infile] [outfile]\\n"
                 "python -m json.tool: error: argument infile: can\\'t open \\'%s\\': %s' % (a[0], e))\n"
                 "try:\n    o = json.loads(t)\nexcept ValueError as e:\n    raise SystemExit(str(e))\n"
                 "s = json.dumps(o, indent=None if '--compact' in sys.argv else 4, sort_keys='--sort-keys' in sys.argv, ensure_ascii='--no-ensure-ascii' not in sys.argv)\n"
                 "if len(a) > 1:\n    open(a[1], 'w').write(s + '\\n')\nelse:\n    print(s)\n",
    "http.server": "import sys, os, http.server\na, port, bind = sys.argv[1:], 8000, None\nwhile a:\n    x = a.pop(0)\n"
                   "    if x in ('-b', '--bind') and a:\n        bind = a.pop(0)\n    elif x in ('-d', '--directory') and a:\n        os.chdir(a.pop(0))\n"
                   "    elif x.isdigit():\n        port = int(x)\n"
                   "try:\n    http.server.test(http.server.SimpleHTTPRequestHandler, port=port, bind=bind)\n"
                   "except KeyboardInterrupt:\n    print('\\nKeyboardInterrupt received, exiting.')\n    sys.exit(0)\n",
}
_LINE = _bashr.LINE  # the line of the command that is carried out
def _first(node):  # the line at which these commands begin; 0: nothing says
    if not isinstance(node, (tuple, list)) or not node:
        return 0
    if node[0] == "simple" and len(node) > 4 and isinstance(node[4], int):
        return node[4]
    if node[0] in ("arith", "cond") and len(node) > 3 and isinstance(node[3], int):
        return node[3]
    for part in node:
        n = _first(part)
        if n:
            return n
    return 0
def _told(text):  # a command as the list of jobs words it: one blank between its words and round | && || ; > <, and inside brackets
    out, quote, i, text = "", "", 0, text.strip()
    while i < len(text):
        c, two = text[i], text[i:i + 2]
        if quote:
            out, quote = out + c, ("" if c == quote else quote)
        elif c == "\\" and i + 1 < len(text):
            out, i = out + two, i + 1
        elif c in "'\"":
            out, quote = out + c, c
        elif c in " \t\n":
            out = out if out.endswith(" ") else out + " "
        elif two in ("&&", "||"):
            out, i = (out if out.endswith(" ") else out + " ") + two + " ", i + 1
        elif c == "|" and two != "|&":
            out = (out if out.endswith(" ") else out + " ") + "| "
        elif c == ";" and two != ";;" and not out.endswith(";"):
            out = out.rstrip(" ") + "; "
        elif two in ("<<", "<(", ">(", ">&", "<&", ">|", "$("):
            out, i = out + two, i + 1
        elif c in "<>":
            op = two if two == ">>" else c
            i += len(op) - 1
            out += op + ("" if text[i + 1:i + 2] in ("", " ", "\t", "\n") else " ")
        else:
            out += c
        i += 1
    out = out.strip()
    if out.startswith("(") and out.endswith(")") and not out.startswith("(("):
        out = "( " + out[1:-1].strip() + " )"
    return out
FORE = _FORE = []  # the programs of their own that this shell waits for at the keys: [number, can it be stopped with Ctrl+Z?]
class Programs(_bashr.Turns):
    def wait(self, pid, stops=False):  # what it ends with. Ctrl+C reaches it as well as the shell: the shell goes on waiting, and stops after it.
        while True:
            try:
                status = _linux.wait(pid, True, stops)  # (stops: below 0 if it was stopped instead)
                break
            except KeyboardInterrupt:
                self.hit = True
        if self.hit and status == 130:
            self.hit = False
            raise KeyboardInterrupt()
        self.hit = False
        return status
    def python(self, argv, io):  # python3 ...: what has to be answered before a program is started, and the modules that -m runs
        k, a = _asks(argv)
        if a in ("-V", "--version", "-VV"):
            yield "Python 3.13.5 (main, Jun 25 2025, 18:55:22) [GCC 14.2.0]\n" if a == "-VV" else "Python 3.13.5\n"
            return 0
        if a in ("-h", "--help", "-?"):
            yield _PYHELP
            return 0
        if a == "-i":
            io.err("python3: (the lab's Python has no -i: start the program without it, or python3 alone for the prompt)\n")
            return 2
        if a != "-m":
            return (yield from self.program(argv, io))
        if k + 1 >= len(argv):
            io.err("Argument expected for the -m option\nusage: python3 [option] ... [-c cmd | -m mod | file | -] [arg] ...\nTry `python -h' for more information.\n")
            return 2
        mod, rest = argv[k + 1], argv[k + 2:]
        if mod == "pip":
            return (yield from self.call(["pip3"] + rest, io))
        if mod in ("venv", "virtualenv"):
            io.err("python3: (the lab's Raspberry Pi has one Python with all its libraries: it needs no virtual environment, and can make none)\n")
            return 1
        if mod in _MODS:
            return (yield from self.program(argv[:k] + ["-c", _MODS[mod]] + rest, io))
        for end in (".py", "/__main__.py"):  # a file of one's own: it runs as the program
            path = self.path(mod.replace(".", "/") + end)
            if os.path.isfile(path):
                return (yield from self.program(argv[:k] + [path] + rest, io))
        try:
            __import__(mod)
        except Exception:
            io.err("/usr/bin/python3: No module named %s\n" % mod)
            return 1
        io.err("python3: (the lab's Python has the library %s, but cannot run it as a program)\n" % mod)
        return 1
    def program(self, argv, io, code=None):
        inp, feeds, fed = io.inp, None, None
        if isinstance(inp, Terminal):
            stdin = None
        elif isinstance(inp, Text):
            stdin = inp.read()
        else:  # what another command gives out: the shell passes it on
            feeds = stdin = _linux.pipe()
            _linux.hold(feeds)
        reads = None
        if io.out is None:
            reads = out = _linux.pipe()
        else:
            out = io.out
        errs = io.errfd if io.errfd is not None else out
        pid = _linux.spawn(argv, code, stdin, out, errs, self.cwd, self.environ(), self.group, None, 0, self.root)
        if not isinstance(pid, int):
            if feeds is not None:
                _linux.drop(feeds)
            if reads is not None:
                _linux.shut(reads)
            io.err(pid[1] + "\n")
            return pid[0]
        held = [pid, self.keys and feeds is None and reads is None]  # (it can be stopped with Ctrl+Z if nothing of the shell's own hangs on it)
        _FORE.append(held)
        done = False
        try:
            while feeds is not None or reads is not None:
                if reads is not None:
                    try:
                        data = _linux.read(reads, feeds is None)
                    except KeyboardInterrupt:
                        self.hit = True
                        continue
                    if data == "":
                        _linux.shut(reads)
                        reads = None
                        continue
                    if data is not None:
                        yield data
                        continue
                if feeds is not None:
                    chunk = inp.chunk()
                    if chunk == "" or not _linux.write(feeds, chunk):
                        _linux.drop(feeds)
                        feeds = None
            status = self.wait(pid, held[1])
            done = True
        finally:
            _FORE.remove(held)
            if feeds is not None:
                _linux.drop(feeds)
            if reads is not None:
                _linux.shut(reads)
            if not done:  # nobody wants the rest of what it does
                _linux.kill(pid, 13)
                _linux.wait(pid, False)
        if status < 0:  # Ctrl+Z
            sig, status = -status, self.parks(pid, _told(self.doing) if self.doing else " ".join(argv), -status)
            self.tell(io)
            if sig == 20 and self.loops:  # (a loop does not go on to its next round then)
                raise Break(self.loops, False)
        return status
)py" R"py(    def file(self, argv, io):  # a file that is to be run as a program
        name = argv[0]
        if "/" not in name:
            path = None
            for d in (self.var("PATH") or "").split(":"):
                if d and os.path.isfile(d.rstrip("/") + "/" + name):
                    path = d.rstrip("/") + "/" + name
                    break
            if path is None:
                import _bashb
                io.err(_bashb.missing(name))
                if False:
                    yield ""
                return 127
        else:
            path = self.path(name)
        if os.path.isdir(path):
            io.err("-bash: " + name + ": Is a directory\n")
            return 126
        if not os.path.exists(path):
            io.err("-bash: " + name + ": No such file or directory\n")
            return 127
        if not (os.stat(path)[0] & 0o111):
            io.err("-bash: " + name + ": Permission denied\n")
            return 126
        try:
            text = self.slurp(path)
        except (OSError, UnicodeDecodeError):
            io.err("-bash: " + name + ": cannot execute binary file: Exec format error\n")
            return 126
        first = text.split("\n", 1)[0]
        if first == "#!/bin/lab":  # one of the lab's own commands, named by where it lies: /usr/bin/ls, /bin/echo. The file says which it is
            second = text.split("\n", 2)[1] if text.count("\n") > 1 else ""
            base = second[2:].split(":", 1)[0] if second.startswith("# ") and ":" in second else path.rsplit("/", 1)[-1]
            if self.tool(base) is None and base not in _PYTHON:
                io.err("-bash: " + name + ": cannot execute: required file not found\n")
                return 127
            status = yield from self.call([base] + argv[1:], io, None, True)
            return status
        if first.startswith("#!"):
            how = first[2:].split()
            if how and how[0].endswith("/env"):
                how = how[1:]
            what = how[0].rsplit("/", 1)[-1] if how else ""
            if what.startswith("python"):
                status = yield from self.program(["python3", path] + argv[1:], io)
                return status
            if what not in ("bash", "sh", "dash"):
                if how and self.tool(what) is not None and ("/" not in how[0] or os.path.isfile(how[0])):  # (#!/usr/bin/awk -f: the file is handed to that command)
                    status = yield from self.call([what] + how[1:] + [path] + argv[1:], io, None, True)
                    return status
                io.err("-bash: " + name + ": " + (how[0] if how else "") + ": bad interpreter: No such file or directory\n")
                return 126
        _linux.costs(_SLOW)
        status = yield from self.script(text, [name] + argv[1:], io)
        return status
    def script(self, text, argv, io, here=False, what=""):  # the commands of a file; here: they are read into this shell itself (source);
        # what: "-c" if they are no file at all
        sub = self if here else self.fork()
        was = sub.params
        if not here:
            import _bashc
            sub.name, sub.keys, sub.funcs, sub.aliases, sub.opts, sub.scripted = argv[0], False, {}, {}, set(), True
            sub.shopts, sub.stack, sub.hashed, sub.level, sub.sources = set(_bashc.SCRIPT), [], {}, 0, ([] if what == "-c" else [argv[0]])
            sub.pid, sub.nested = _linux.pipe(), True  # ($$: a number that nothing else has)
            sub.jobs, sub.cur, sub.prev, sub.born, sub.began = [], 0, 0, False, time.time()  # ($SECONDS counts from here)
            sub.vars["SHLVL"] = str(int(sub.vars.get("SHLVL") or 0) + 1) if str(sub.vars.get("SHLVL") or "0").isdigit() else "1"
            _linux.shut(sub.pid)
            for k in list(sub.vars):
                if k not in sub.exported:
                    del sub.vars[k]
        if not here or len(argv) > 1:
            sub.params = argv[1:]
        try:
            if here:
                sub.sources.append(argv[0])  # (a script says of a mistake in which file it was, and in which of its lines)
                try:
                    status = yield from sub.lines(text, io, 1, False, "" if sub.scripted else argv[0])
                finally:
                    sub.sources.pop()
            else:
                def inner(mine):
                    mine.err = sub.through(mine.err)
                    try:
                        ended = yield from sub.lines(text, mine, 1, False, what)
                    except Exit as e:
                        ended = e.status
                    except Return as r:
                        ended = r.status
                    if sub.traps.get("EXIT"):  # what it wanted to be done at its end: that goes where its own output goes
                        sub.status = ended
                        try:
                            yield from sub.trapped("EXIT", mine)
                        except Exit as e:
                            ended = e.status
                        except (Return, Break, Failed):
                            pass
                        sub.traps.pop("EXIT", None)
                    return ended
                status = yield from sub.own(io, inner)
        except Failed as e:
            io.err("-bash: " + e.text + "\n" if here else e.text + "\n")
            status = e.status
        except Return as r:
            status = r.status
        except Exit as e:
            if here:
                raise
            status = e.status
        finally:
            if here:
                sub.params = was
            else:
                sub.leave(io)
        return status
    def trapped(self, key, io):  # what was to be done at this signal; $? is afterwards what it was
        what, keep = self.traps.get(key), self.status
        if not what:
            return
        yield from self.lines(what, io, 1, False, {"EXIT": "exit trap", "ERR": "error trap", "DEBUG": "debug trap", "RETURN": "return trap"}.get(key, "trap"))
        self.status = keep  # (bash counts the lines of such commands from 1 as well)
    def halts(self, io):  # exit: a shell at the keys does not go while jobs are stopped, unless it is asked twice
        self.reap()
        if self.prevb in ("exit", "logout", "jobs") or not [j for j in self.jobs if j[3] is None and j[4] and j[6]]:
            return False
        io.err("There are stopped jobs.\n")
        self.prevb = self.thisb = "exit"
        return True
    def leave(self, io):  # what was to be done at the end (trap ... EXIT)
        if self.keys:  # (what was stopped does not stay so for ever when its shell goes: it is asked to end)
            for j in self.jobs:
                if j[3] is None and j[4] and j[6]:
                    _linux.kill(-(_linux.group(j[1]) or j[1]), 15)
                    _linux.kill(-(_linux.group(j[1]) or j[1]), 18)
        what = self.traps.pop("EXIT", None)
        if what:
            try:
                for chunk in self.lines(what, io, 1, False, "exit trap"):
                    if io.out is not None:
                        _linux.write(io.out, chunk)
            except (Exit, Return, Break, Failed, Discard, Incomplete, Wrong):
                pass
    def start(self, node, source, io):  # cmd & : it runs beside the shell
        argv = None
        if node[0] == "simple" and node[2] and not node[1]:
            try:
                argv = _bashx.fields(self, node[2], io)
            except Failed as e:
                io.err("-bash: " + e.text + "\n")
                return
            if not argv or argv[0] not in _PYTHON or argv[0] in self.funcs or _asks(argv)[1] in _OWN:  # (python3 -m ...: the shell has to see to it)
                argv = None
        if argv is not None and node[3]:  # python3 log.py > log.txt &: the files are opened as for any command, and the program itself is the job ($! is its number)
            got = []
            def go(below):
                out = below.out if below.out is not None else -1
                got.append(_linux.spawn(argv, None, below.inp.read() if isinstance(below.inp, Text) else "", out, below.errfd if below.errfd is not None else out, self.cwd,
                                        self.environ(), 0, None, 0, self.root))
                if False:
                    yield ""
                return 0
            for piece in self.redirect(node[3], io, go):
                pass
            if not got:
                return
            pid = got[0]
        elif argv is not None:
            out = io.out if io.out is not None else -1
            pid = _linux.spawn(argv, None, "", out, io.errfd if io.errfd is not None else out, self.cwd, self.environ(), 0, None, 0, self.root)
        else:
            import _bashb
            state = _bashb.pack(self, _first(node) or max(1, _LINE[0]))
            out = io.out if io.out is not None else -1
            # (In the list of what runs it is called as on a real system: a plain command by its own words, anything else is a copy of the shell.)
            plain = source.strip()
            shown = plain.split() if plain and not [c for c in plain if not (c.isalnum() or c in " _./=:,+@%-")] and "=" not in plain.split()[0] else ["-bash"]
            pid = _linux.spawn(shown, "import _bash\n_bash.main()\n", "", out, io.errfd if io.errfd is not None else out, self.cwd, self.environ({"\x01state": state, "\x01source": source}), 0, None, 0,
                               self.root)
        if not isinstance(pid, int):
            io.err("-bash: " + pid[1] + "\n")
            return
        self.last = pid
        j = [max([x[0] for x in self.jobs] + [0]) + 1, pid, _told(source), None, 0, True, True]
        self.jobs.append(j)
        self.settle()
        if not self.keys:  # (begun in brackets or in a script: when that is over nobody asks about it any more, so the shell that it belongs to does, quietly)
            self.loose.append(pid)
        if self.keys:
            io.err("[%d] %d\n" % (j[0], pid))
)py", nullptr},
    {"_bashr", kPi, R"py(
import os, _linux
import _bashx
from _bashx import Failed, Discard, IO, Text, Terminal, why
# Where a command reads from and where what it gives out goes: > < >> 2>&1 and the rest, the numbers 3 to 9 that a shell
# opens for itself (exec 3< file), and the shell's own words for a mistake. A part of the shell: _bash.Shell is one of these.
LINE = [0]  # the line of the command that is carried out (of the script that is read)
class Turns:
    # ---- Input and outputs by their numbers. 0, 1 and 2 are what a command is given (IO); 3 to 9 are the shell's own:
    # {number: ["w", stream] or ["r", Source]}. exec turns them for good, anything else for one command.
    def source(self, target, io):  # what is read from this file
        if target == "/dev/null":
            return Text("")
        if target in ("/dev/tty", "/dev/console"):
            return Terminal()
        if target in ("/dev/stdin", "/dev/fd/0"):
            return io.inp
        if target.startswith("/dev/fd/") and target[8:].isdigit():
            return self.same(int(target[8:]), io, "r")[1]
        try:
            return Text(self.slurp(self.path(target)))
        except OSError as e:
            raise Failed(target + ": " + why(e))
        except UnicodeDecodeError:
            raise Failed(target + ": cannot be read as text")
    def same(self, n, io, way=None):  # what this number is at the moment, to be another number as well (2>&1, >&3, <&3)
        if n == 0:
            got = ["r", io.inp]
        elif n == 1:
            got = ["w", io.out]
        elif n == 2:
            got = ["w", io.errfd]
        else:
            got = self.fds.get(n)
        if got is not None and way == "w" and got[0] == "r" and n in self.both:
            raise Failed("%d: (the lab's shell has opened this for reading only, although <> asks for both)" % n)
        if got is None or (way is not None and got[0] != way):
            raise Failed("%d: Bad file descriptor" % n)
        if got[1] is None:  # (its text goes through the shell's own hands, to a pipe or into $(...): there is no stream to name)
            raise Failed("(the lab's shell cannot copy an output that it collects itself: copy it where nothing collects it, as at the beginning of a script)")
        return got
    def lasting(self, redirs, io):  # exec with nothing but these: from now on it is so
        try:
            for fd, op, word in redirs:
                mark = len(self.temps)
                target = _bashx.text(self, word, io)
                if [1 for t in self.temps[mark:] if t[1] is not None]:  # exec > >(commands): they would be given the text when exec itself is over
                    raise Failed("(the lab's shell cannot turn an output to >(commands) for good: write the commands after a | instead)")
                n = fd if fd is not None else (0 if op in ("<", "<<", "<<<", "<&", "<>") else 1)
                self.both.discard(n)
                if op in ("<<", "<<<"):
                    got = ["r", Text(target if op == "<<" else target + "\n")]
                elif op in ("<", "<>"):
                    if op == "<>":
                        self.made(target)
                        self.both.add(n)
                    got = ["r", self.source(target, io)]
                elif op == ">&" and n == 2 and target == "1" and io.out is None and io.held is not None:
                    got = ["w", None]  # (in a script whose output somebody collects: what it says of mistakes goes the same way)
                elif op in (">&", "<&") and target == "-":
                    got = None
                elif op in (">&", "<&") and target.isdigit():
                    got = list(self.same(int(target), io))
                else:
                    if "C" in self.opts and op in (">", "&>", ">&") and os.path.isfile(self.path(target)):
                        raise Failed(target + ": cannot overwrite existing file")
                    got = ["w", self.sink(target, op in (">>", "&>>"), io)]
                    if op in ("&>", "&>>", ">&"):
                        self.turn(2, got, io)
                        n = 1
                self.turn(n, got, io)
        except Failed as e:
            io.err("-bash: " + e.text + "\n")
            if e.word:  # (the name of the file could not be worked out: the line is given up)
                raise Discard(1, e.ends)
            return 1
        return 0
    def turn(self, n, got, io):  # this number is that from now on; None: it is closed
        if n == 0:
            io.inp = Text("") if got is None else got[1]
        elif n == 1:
            io.out = -1 if got is None else got[1]
        elif n == 2 and got is not None and got[1] is None:
            io.err, io.errfd, io.joined = self.through(io.held.append), None, True
        elif n == 2:
            io.errfd = -1 if got is None else got[1]
            io.err, io.joined = self.writer(io.errfd), False
        elif got is None:
            self.fds.pop(n, None)
        else:
            self.fds[n] = got
    def own(self, io, inner):  # a shell of its own (a script, what stands in brackets): what exec turns there is not turned for the one that called it
        mine = IO(io.inp, io.out, io.err, io.errfd, io.joined)
        mine.held = []
        gen, status = inner(mine), 0
        try:
            while True:
                try:
                    chunk = next(gen)
                except StopIteration as e:
                    status = e.value or 0
                    break
                if mine.held:
                    yield "".join(mine.held)
                    del mine.held[:]
                if mine.out == io.out:
                    yield chunk
                elif mine.out != -1:
                    _linux.write(mine.out, chunk)
            if mine.held:
                yield "".join(mine.held)
        finally:
            gen.close()
        return status
    def made(self, target):  # N<>file: the file is there afterwards
        path = self.path(target)
        if not os.path.exists(path):
            try:
                open(path, "a").close()
            except OSError as e:
                raise Failed(target + ": " + why(e))
    def redirect(self, redirs, io, inner):  # inner(io) is carried out with its input and outputs turned as it says
        if not redirs:
            return (yield from inner(io))
        out, err, inp, opened, waiting, kept = "up", "err", io.inp, [], [], []
        try:
            for fd, op, word in redirs:
                target = _bashx.text(self, word, io)
                n = fd if fd is not None else (0 if op in ("<", "<<", "<<<", "<&", "<>") else 1)
                if op == "<>":  # (for reading and writing: the lab's shell reads it)
                    self.made(target)
                    op = "<"
                if op in (">", ">>", ">|") and (target in ("/dev/stdout", "/dev/stderr") or (target.startswith("/dev/fd/") and target[8:].isdigit())):
                    op, target = ">&", "1" if target == "/dev/stdout" else "2" if target == "/dev/stderr" else target[8:]  # (the same as >&1, >&2, >&3)
                if op in ("<<", "<<<", "<"):
                    got = Text(target if op == "<<" else target + "\n") if op != "<" else self.source(target, io)
                    if n == 0:
                        inp = got
                    else:
                        kept.append((n, self.fds.get(n)))
                        self.fds[n] = ["r", got]
                elif op in (">&", "<&") and (target.isdigit() or target == "-"):
                    t = -1 if target == "-" else int(target)
                    if n == 0:
                        inp = Text("") if t < 0 else io.inp if t == 0 else self.same(t, io, "r")[1]
                    elif n in (1, 2):
                        to = -1 if t < 0 else out if t == 1 else err if t == 2 else self.same(t, io, "w")[1]
                        if n == 2:
                            err = to
                        else:
                            out = to
                    else:  # 3>&1: the shell's own number is what that one is now
                        kept.append((n, self.fds.get(n)))
                        if t < 0:
                            self.fds.pop(n, None)
                        elif t in (1, 2):
                            now = out if t == 1 else err
                            self.fds[n] = list(self.same(1 if now == "up" else 2, io)) if now in ("up", "err") else ["w", now]
                        else:
                            self.fds[n] = list(self.same(t, io))
                else:
                    if "C" in self.opts and op in (">", "&>", ">&") and os.path.isfile(self.path(target)):  # set -C: what is there is not written over
                        raise Failed(target + ": cannot overwrite existing file")
                    s = self.sink(target, op in (">>", "&>>"), io)
                    opened.append(s)
                    if op in ("&>", "&>>", ">&"):
                        out = err = s
                    elif n == 2:
                        err = s
                    elif n == 1:
                        out = s
                    else:
                        kept.append((n, self.fds.get(n)))
                        self.fds[n] = ["w", s]
        except Failed as e:
            for s in opened:
                if s > 0:
                    _linux.shut(s)
            for n, was in reversed(kept):
                self.turn(n, was, io)
            io.err("-bash: " + e.text + "\n")
            if e.word:
                raise Discard(1, e.ends)
            return 1
        # What the command inside is told: where its output goes if that is a stream, and what it does with mistakes.
        below = io.out if out == "up" else io.errfd if out == "err" else out
        if err == "err":
            say, fd2, joined = io.err, io.errfd, io.joined
        elif err == "up":
            if io.out is None:
                say, fd2, joined = self.through(waiting.append), None, True
            else:
                say, fd2, joined = self.writer(io.out), io.out, False
        else:
            say, fd2, joined = self.writer(err), err, False
        gen, status = inner(IO(inp, below, say, fd2, joined)), 0
        try:
            while True:
                try:
                    chunk = next(gen)
                except StopIteration as e:
                    status = e.value or 0
                    break
                for t in waiting:
                    yield t
                del waiting[:]
                if out == "up":
                    yield chunk
                elif out == "err":
                    if io.joined:
                        yield chunk
                    else:
                        io.err(chunk)
                elif out != -1:
                    _linux.write(out, chunk)
            for t in waiting:
                yield t
        finally:
            gen.close()
            for s in opened:
                if s > 0:
                    _linux.shut(s)
            for n, was in reversed(kept):  # (the shell's own numbers are again what they were)
                if was is None:
                    self.fds.pop(n, None)
                else:
                    self.fds[n] = was
        return status
)py" R"py(    def writer(self, n):
        def write(t):
            if n != -1:
                _linux.write(n, self.named(t))
        return write
    def named(self, t):  # what the shell itself says of a mistake: a script names itself and the line that it was at, as bash does
        if not t.startswith("-bash: ") or self.name == "-bash":
            return t
        if self.keys or self.born:  # (a shell that was started at the prompt: bash)
            return self.title() + t[5:]
        if not self.scripted:
            return t
        return "%s: line %d: %s" % (self.title(), LINE[0], t[7:])
    def through(self, say):  # the same function for what is said of mistakes, with the shell's own words put right
        def go(t):
            say(self.named(t))
        return go
)py", nullptr},
    {"_bashp", kPi, R"py(
import os
# What a line of the shell means: its words, what is quoted in them, and how its commands hang together.
# parse(text, first line) gives a tree; Parser.one() the commands of one line at a time, as bash reads them.
class Incomplete(Exception):  # the text ends in the middle of something, and more of it is needed; what: the sign that is still open, at: where
    def __init__(self, what=None, at=0):
        self.what, self.at = what, at
class Wrong(Exception):  # it cannot be read; line, source: in which line that is and what stands there, where the parser knows
    def __init__(self, text, line=0, source=None):
        self.text, self.line, self.source = text, line, source
_META = " \t\n|&;()<>"
_OPS = ("&&", "||", ";;&", ";;", ";&", "<<<", "<<-", "<<", ">>", "&>>", "&>", ">&", "<&", ">|", "<>", "|&", "|", "&", ";", "(", ")", "<", ">")
_REDIR = ("<", ">", ">>", "<<", "<<-", "<<<", ">&", "<&", "&>", "&>>", ">|", "<>")
_FIRST = (None, "n", "&&", "||", ";;", ";&", ";;&", "|", "|&", "&", ";", "(", "if", "then", "elif", "else", "while", "until", "do", "{", "!")
_BEGIN = ("&&", "||", ";;&", ";;", ";&", "|&", "|", "&", ";", "(", ")")  # after these a command begins (for alias)
_KEEP = ("if", "then", "elif", "else", "while", "until", "do", "{", "!", "time")  # and after these words, where they begin one themselves
_ENDS = (")", ";;", ";&", ";;&")
_ESC = {"n": "\n", "t": "\t", "r": "\r", "a": "\a", "b": "\b", "e": "\x1b", "E": "\x1b", "f": "\f", "v": "\v", "\\": "\\", "'": "'", '"': '"', "0": "\0"}
def _signs(codes):  # the signs that bytes written as \xHH or \NNN stand for: as UTF-8 reads them, and else each by its own number
    out, i = "", 0
    while i < len(codes):
        b = codes[i]
        n = 1 if 0xC2 <= b < 0xE0 else 2 if 0xE0 <= b < 0xF0 else 3 if 0xF0 <= b < 0xF5 else 0
        rest = codes[i + 1:i + 1 + n]
        if n == 0 or len(rest) < n or [r for r in rest if r < 0x80 or r > 0xBF]:
            out += chr(b)
            i += 1
            continue
        v = b & (0x1F if n == 1 else 0x0F if n == 2 else 0x07)
        for r in rest:
            v = v * 64 + (r & 0x3F)
        out += chr(v)
        i += 1 + n
    return out
def unescape(s):  # what stands for other letters in $'...' and for echo -e
    out, i, codes = "", 0, []
    while i < len(s):
        c = s[i]
        d = s[i + 1] if c == "\\" and i + 1 < len(s) else ""
        if codes and d != "x" and not (d != "" and d in "01234567"):
            out, codes = out + _signs(codes), []
        if d == "":
            out += c
            i += 1
        elif d == "x":
            h = ""
            while len(h) < 2 and s[i + 2 + len(h):i + 3 + len(h)] in tuple("0123456789abcdefABCDEF"):
                h += s[i + 2 + len(h)]
            if h:
                codes.append(int(h, 16))
            else:
                out, codes = out + _signs(codes) + "\\x", []
            i += 2 + len(h)
        elif d in "01234567":
            h, j = "", i + (2 if d == "0" else 1)
            while len(h) < 3 and s[j:j + 1] in tuple("01234567"):
                h += s[j]
                j += 1
            codes.append(int(h, 8) & 255 if h else 0)
            i = j
        elif d == "c":
            return out, True
        else:
            out += _ESC.get(d, "\\" + d)
            i += 2
    return out + _signs(codes), False
def is_name(s):
    return s != "" and not s[0].isdigit() and s.replace("_", "a").isalnum() and s.isascii()
class Lexer:
    def __init__(self, text, aliases=None):
        self.s, self.i, self.toks, self.docs = text, 0, [], []
        # For alias: may a command begin here? The names that are being put in, and up to where; from where the next word counts as well
        # (an alias that ends in a blank); is the next word the name of a file? Are these the values of NAME=( ... )?
        self.aliases, self.cmd, self.names, self.spill, self.skip, self.inarr, self.was = aliases, True, [], -1, False, False, True
    def last(self):  # what stands before: an operator, a word that begins something, a new line, or nothing yet
        if not self.toks:
            return None
        t = self.toks[-1]
        if t[0] == "w" and len(t[1]) == 1 and t[1][0][0] == "l" and not t[1][0][2]:
            return t[1][0][1]
        return t[1] if t[0] == "o" else t[0]
    def run(self):
        while self.more():
            pass
        return self.toks
    def more(self):  # reads on until there is one thing more; False: the text is at its end
        had = len(self.toks)
        while self.i < len(self.s) and len(self.toks) == had:
            self.step()
        if len(self.toks) > had:
            return True
        if self.docs:
            raise Incomplete()
        return False
    def step(self):
        s, n = self.s, len(self.s)
        c = s[self.i]
        if c == "\\" and s[self.i + 1:self.i + 2] == "\n":
            self.i += 2
        elif c in " \t":
            self.i += 1
        elif c == "\n":
            self.toks.append(("n", None, self.i, self.i + 1))
            self.i += 1
            self.cmd = True
            self.bodies()
        elif c == "#":
            k = s.find("\n", self.i)
            self.i = n if k < 0 else k
        elif c == "(" and s[self.i + 1:self.i + 2] == "(" and (self.last() in _FIRST or self.last() == "for"):
            j = self.closing(self.i)
            if s[j - 1] != ")":
                self.op()
                return
            self.toks.append(("a", s[self.i + 2:j - 1], self.i, j + 1))
            self.i, self.cmd = j + 1, False
        elif c in "<>" and s[self.i + 1:self.i + 2] == "(":  # <(commands): a word, the name of a file with what they give out
            self.word()
        elif c in "|&;()<>":
            self.op()
        elif not self.alias():
            self.word()
    def alias(self):  # a word that stands for other words (alias): they are put in its place in the text, and read instead of it
        told = 0 <= self.spill <= self.i
        if self.aliases is None or self.skip or not (self.cmd or told):
            return False
        s, j = self.s, self.i
        while j < len(s) and s[j] not in _META:
            j += 1
        name = s[self.i:j]
        if told:
            self.spill = -1
        if name not in self.aliases or [x for x in self.names if x[0] == name and self.i < x[1]]:
            return False
        if self.toks and self.toks[-1][0] == "o" and self.toks[-1][1] in (";;", ";&", ";;&") and s[j:].lstrip(" \t")[:1] in (")", "|"):
            return False  # (a pattern of case)
        new = self.aliases[name]
        grown = len(new) - len(name)
        self.names = [(x[0], x[1] + grown) for x in self.names if self.i < x[1]] + [(name, self.i + len(new))]
        if self.spill > self.i:
            self.spill += grown
        self.s = s[:self.i] + new + s[j:]
        if new[-1:] in (" ", "\t"):
            self.spill = self.i + len(new)
        return True
    def op(self):
        s, i = self.s, self.i
        for o in _OPS:
            if s.startswith(o, i):
                break
        if o == "(" and self.toks and self.toks[-1][0] == "w" and self.toks[-1][3] == i and s[i - 1:i] == "=":
            self.inarr, self.was = True, self.cmd  # NAME=( ... ): its values are no commands
        self.toks.append(("o", o, i, i + len(o)))
        self.i = i + len(o)
        if self.inarr:
            self.cmd = False
            if o == ")":
                self.inarr, self.cmd = False, self.was
        elif o in _BEGIN:
            self.cmd = True
        elif o in _REDIR:
            self.skip = True
        if o in ("<<", "<<-"):  # a here-document: its text begins in the next line, and this word ends it
            while s[self.i:self.i + 1] in (" ", "\t"):
                self.i += 1
            a = self.i
            parts = self.parts(_META, 0)
            if not parts:
                raise Wrong("syntax error near unexpected token `newline'")
            self.docs.append(("".join([p[1] for p in parts if p[0] == "l"]), o == "<<-", any([p[2] for p in parts if p[0] == "l"]), len(self.toks)))
            self.toks.append(("w", [], a, self.i))
            self.skip = False
    def bodies(self):
        s = self.s
        for end, tabs, plain, at in self.docs:
            body = ""
            while True:
                if self.i >= len(s):
                    raise Incomplete()
                k = s.find("\n", self.i)
                line = s[self.i:] if k < 0 else s[self.i:k]
                self.i = len(s) if k < 0 else k + 1
                if tabs:
                    line = line.lstrip("\t")
                if line == end:
                    break
                if k < 0:
                    raise Incomplete()
                body += line + "\n"
            if plain:
                parts = [("l", body, 1)]
            else:
                sub = Lexer(body)
                parts = sub.parts("", 2)
            self.toks[at][1].extend(parts)  # (the same list still: whoever has read this word already has its text now)
        self.docs = []
)py" R"py(    def word(self):
        start = self.i
        parts = self.parts(_META, 0)
        if len(parts) == 1 and parts[0][0] == "l" and not parts[0][2] and parts[0][1].isdigit() and self.s[self.i:self.i + 1] in ("<", ">"):
            self.toks.append(("io", int(parts[0][1]), start, self.i))
            return
        self.toks.append(("w", parts, start, self.i))
        if self.skip:
            self.skip = False
        elif self.cmd:  # does a command still begin after it? After if, then, ! ... and after NAME=value it does.
            first = parts[0] if parts and parts[0][0] == "l" and not parts[0][2] else None
            eq = first[1].find("=") if first is not None else -1
            name = first[1][:eq].rstrip("+") if eq > 0 else ""
            if name.endswith("]") and "[" in name:
                name = name[:name.index("[")]
            self.cmd = (first is not None and len(parts) == 1 and first[1] in _KEEP) or is_name(name)
    def closing(self, i):  # where the bracket that opens at i closes
        s, n, deep, j = self.s, len(self.s), 0, i
        while j < n:
            c = s[j]
            if c == "\\":
                j += 2
                continue
            if c == "'":
                k = s.find("'", j + 1)
                if k < 0:
                    raise Incomplete("'", j)
                j = k + 1
                continue
            if c == '"':
                a = j
                j += 1
                while j < n and s[j] != '"':
                    j += 2 if s[j] == "\\" else 1
                if j >= n:
                    raise Incomplete('"', a)
            elif c == "(":
                deep += 1
            elif c == ")":
                deep -= 1
                if deep == 0:
                    return j
            j += 1
        raise Incomplete(")", i)
    def parts(self, stop, mode):  # mode 0: a word; 1: within "..."; 2: a here-document; 3: within ${...}; 4: that within "...";
        s, n, out = self.s, len(self.s), []  # 5: what is put in (${x/a/THIS}) within "..."
        q = 1 if mode in (1, 2, 4, 5) else 0
        plain = 0 if mode == 5 else q  # (there an & stands for what was found, unless it is quoted by itself)
        def lit(t, quoted):
            if out and out[-1][0] == "l" and out[-1][2] == quoted:
                out[-1] = ("l", out[-1][1] + t, quoted)
            else:
                out.append(("l", t, quoted))
        while self.i < n:
            c = s[self.i]
            if mode == 0 and c in "<>" and s[self.i + 1:self.i + 2] == "(":
                j = self.closing(self.i + 1)
                out.append(("ps", s[self.i + 2:j], c))
                self.i = j + 1
                continue
            if c in stop and (mode != 0 or c != "#"):
                return out
            if c == "\\":
                d = s[self.i + 1:self.i + 2]
                if d == "":
                    if mode == 2:
                        lit("\\", 1)
                        self.i += 1
                        continue
                    raise Incomplete()
                if d == "\n":
                    self.i += 2
                elif q and d not in ("$", "`", '"', "\\") and not (mode in (4, 5) and d == "}") and not (mode == 5 and d == "&"):
                    lit("\\" + d, 1)
                    self.i += 2
                else:
                    lit(d, 1)
                    self.i += 2
            elif c == "'" and not q:
                k = s.find("'", self.i + 1)
                if k < 0:
                    raise Incomplete("'", self.i)
                lit(s[self.i + 1:k], 1)
                self.i = k + 1
            elif c == '"' and mode != 2:
                if mode == 1:
                    return out
                a = self.i
                self.i += 1
                if mode in (4, 5):
                    continue
                try:
                    inside = self.parts('"', 1)
                except Incomplete as e:
                    if e.what == '"' and e.at < 0:
                        e.at = a
                    raise
                for p in inside:
                    if p[0] == "l":
                        lit(p[1], 1)
                    else:
                        out.append(p)
                lit("", 1)
                self.i += 1
            elif c == "$":
                d = s[self.i + 1:self.i + 2]
                if d == "'" and not q:
                    k = self.i + 2
                    while k < n and s[k] != "'":
                        k += 2 if s[k] == "\\" else 1
                    if k >= n:
                        raise Incomplete("'", self.i)
                    lit(unescape(s[self.i + 2:k])[0], 1)
                    self.i = k + 1
                else:
                    p = self.dollar(q)
                    if p is None:
                        lit("$", plain)
                        self.i += 1
                    else:
                        out.append(p)
            elif c == "`":
                k = self.i + 1
                while k < n and s[k] != "`":
                    k += 2 if s[k] == "\\" else 1
                if k >= n:
                    raise Incomplete("`", self.i)
                out.append(("c", s[self.i + 1:k].replace("\\`", "`").replace("\\$", "$").replace("\\\\", "\\"), q))
                self.i = k + 1
            else:
                lit(c, plain)
                self.i += 1
        if mode in (1, 3, 4, 5):
            raise Incomplete('"' if mode == 1 else "}", -1)
        return out
    def inner(self, text):  # the commands of $( ... ) are read with the line that they stand in: a mistake in them is one of that line.
        try:                # (They count as the line of the command that they stand in: 0 says that.)
            return parse(text, 0, True, self.aliases)
        except Incomplete:
            raise Wrong("syntax error near unexpected token `)'")
        except Wrong as e:
            raise Wrong(e.text + (" while looking for matching `)'" if e.text.startswith("syntax error") and " while looking " not in e.text else ""))
    def dollar(self, q):  # what begins with the $ at self.i; None: it is only a $
        s, i = self.s, self.i
        c = s[i + 1:i + 2]
        if c == "(":
            j = self.closing(i + 1)
            if s[i + 2:i + 3] == "(" and s[j - 1] == ")" and self.closing(i + 2) == j - 1:
                self.i = j + 1
                return ("a", s[i + 3:j - 1], q)
            self.i = j + 1
            return ("c", s[i + 2:j], q, self.inner(s[i + 2:j]))
        if c == "{":
            return self.braces(q)
        if c.isalpha() or c == "_":
            j = i + 2
            while j < len(s) and (s[j].isalnum() or s[j] == "_") and s[j].isascii():
                j += 1
            self.i = j
            return ("v", s[i + 1:j], None, None, None, q)
        if c != "" and c in "0123456789@*#?$!-":
            self.i = i + 2
            return ("v", c, None, None, None, q)
        return None
    def braces(self, q):  # ${name}, ${name:-word}, ${#name}, ${name%pattern}, ${name/this/that}, ${name:from:count}, ${name[index]}
        s, n = self.s, len(self.s)
        j = self.i + 2
        if s[j:j + 1] == "!" and (s[j + 1:j + 2].isalpha() or s[j + 1:j + 2] == "_"):
            k = j + 1
            while k < n and (s[k].isalnum() or s[k] == "_") and s[k].isascii():
                k += 1
            name = s[j + 1:k]
            if s[k:k + 4] in ("[@]}", "[*]}"):
                self.i = k + 4
                return ("v", name, s[k + 1], "keys", None, q)
            if s[k:k + 2] in ("*}", "@}"):
                self.i = k + 2
                return ("v", name, s[k], "names", None, q)
            if s[k:k + 1] == "}":
                self.i = k + 1
                return ("v", name, None, "ref", None, q)
            if k >= n:
                raise Incomplete()
            raise Wrong("${!" + name + s[k:k + 8].split("\n")[0].split("}")[0] + "}: bad substitution")
        count = s[j:j + 1] == "#" and s[j + 1:j + 2] not in ("}", "")
        if count:
            j += 1
        a = j
        if s[j:j + 1] != "" and s[j] in "@*#?$!-":
            j += 1
        else:
            while j < n and (s[j].isalnum() or s[j] == "_") and s[j].isascii():
                j += 1
        name, index = s[a:j], None
        if name == "":
            raise Wrong("${" + s[a:a + 12].split("\n")[0] + ": bad substitution")
        if s[j:j + 1] == "[":
            k = s.find("]", j)
            if k < 0:
                raise Incomplete()
            index, j = s[j + 1:k], k + 1
        if j >= n:
            raise Incomplete()
        if count:
            if s[j] != "}":
                raise Wrong("${#" + name + s[j:j + 8].split("\n")[0] + ": bad substitution")
            self.i = j + 1
            return ("v", name, index, "len", None, q)
        if s[j] == "}":
            self.i = j + 1
            return ("v", name, index, None, None, q)
        op = None
        for o in (":-", ":=", ":+", ":?", "##", "%%", "//", "^^", ",,", "~~", "-", "=", "+", "?", "#", "%", "/", "^", ",", "~", ":"):
            if s.startswith(o, j):
                op = o
                break
        if op is None:
            raise Wrong("${" + name + s[j:j + 8].split("\n")[0] + ": bad substitution")
        self.i = j + len(op)
        if op == ":":
            k = s.find("}", self.i)
            if k < 0:
                raise Incomplete()
            arg, self.i = s[self.i:k], k + 1
            return ("v", name, index, op, arg, q)
        if op in ("/", "//"):  # (a pattern is read as it stands, whether the whole stands within "..." or not)
            arg = (self.parts("/}", 3), [])
            if s[self.i:self.i + 1] == "/":
                self.i += 1
                arg = (arg[0], self.parts("}", 5 if q else 3))
        else:
            arg = self.parts("}", 4 if q and op[0] not in "#%^,~" else 3)
        if self.i >= n:
            raise Incomplete()
        self.i += 1
        return ("v", name, index, op, arg, q)
)py" R"py(def _word(parts):  # the word itself if nothing in it is quoted or stands for something else
    return parts[0][1] if len(parts) == 1 and parts[0][0] == "l" and not parts[0][2] else None
def _plain(tok):
    return _word(tok[1]) if tok is not None and tok[0] == "w" else None
_DECLARE = ("declare", "typeset", "local", "export", "readonly")
class Parser:
    def __init__(self, text, first=1, flat=False, aliases=None):
        self.lex = Lexer(text, aliases)  # (its text changes where an alias is put in: self.lex.s is what counts)
        self.toks, self.i, self.first, self.flat = self.lex.toks, 0, first, flat
    def peek(self, k=0):
        while self.i + k >= len(self.toks) and self.lex.more():
            pass
        return self.toks[self.i + k] if self.i + k < len(self.toks) else None
    def op(self):  # the operator that comes next, or None
        t = self.peek()
        return t[1] if t is not None and t[0] == "o" else None
    def word(self):  # the plain word that comes next, or None
        return _plain(self.peek())
    def line(self, end=False):  # the line of what comes next; end: the one where it ends (bash numbers a command when it has read its first word)
        t = self.peek()
        if self.flat:
            return self.first
        return self.first + (self.lex.s.count("\n", 0, t[3 if end else 2]) if t else self.lex.s.count("\n"))
    def fail(self):
        t = self.peek()
        if t is None:
            raise Incomplete()
        s = self.lex.s
        what = "newline" if t[0] == "n" else t[1] if t[0] == "o" else s[t[2]:t[3]]
        a, b = s.rfind("\n", 0, t[2]) + 1, s.find("\n", t[2])
        raise Wrong("syntax error near unexpected token `%s'" % what, self.line(), s[a:len(s) if b < 0 else b])
    def blank(self):
        while self.peek() is not None and self.peek()[0] == "n":
            self.i += 1
    def expect(self, w):
        if self.word() != w:
            self.fail()
        self.i += 1
    def list(self, ends=(), single=False):  # commands, one after the other, up to one of these words (which stays); and after which of
        items, lasts = [], []               # them a line ends. single: those of one line only
        self.blank()
        while self.peek() is not None and self.word() not in ends and self.op() not in _ENDS:
            a = self.peek()[2]
            node = self.andor()
            b = self.toks[self.i - 1][3]
            o, t = self.op(), self.peek()
            if o in (";", "&"):
                self.i += 1
            elif t is not None and t[0] != "n" and self.word() not in ends and o not in _ENDS:
                self.fail()
            items.append((node, o == "&", self.lex.s[a:b]))
            t = self.peek()
            lasts.append(t is None or t[0] == "n")
            if single and lasts[-1]:
                break
            self.blank()
        return ("list", items, lasts)
    def one(self):  # the commands of the next line (of more lines, where they end in the middle of something); None: nothing is left
        self.blank()
        if self.peek() is None:
            return None
        tree = self.some((), True)
        if self.peek() is not None and self.peek()[0] != "n":  # (a bracket that closes nothing ...)
            self.fail()
        return tree
    def some(self, ends, single=False):  # commands up to one of these words: one at least
        tree = self.list(ends, single)
        if not tree[1]:
            self.fail()
        return tree
    def values(self):  # the words of NAME=( ... ), after its bracket
        rest = []
        while True:
            self.blank()
            u = self.peek()
            if u is None:
                raise Incomplete()
            if u[0] != "w":
                break
            rest.append(u[1])
            self.i += 1
        if self.op() != ")":
            self.fail()
        self.i += 1
        return rest
    def andor(self):
        first, rest = self.pipeline(), []
        while self.op() in ("&&", "||"):
            o = self.op()
            self.i += 1
            self.blank()
            rest.append((o, self.pipeline()))
        return ("andor", first, rest) if rest else first
    def pipeline(self):
        negate, timed = False, ""
        while self.word() in ("!", "time"):
            if self.word() == "time":  # time PIPELINE: how long all of it takes
                timed, self.i = "bash", self.i + 1
                if self.word() == "-p":
                    timed, self.i = "posix", self.i + 1
            else:
                negate = not negate
                self.i += 1
        t = self.peek()
        if timed and (t is None or t[0] == "n" or (t[0] == "o" and t[1] in (";", "&", ")", ";;"))):
            return ("timed", None, timed == "posix")
        cmds, both = [self.command()], []
        while self.op() in ("|", "|&"):
            both.append(self.op() == "|&")
            self.i += 1
            self.blank()
            cmds.append(self.command())
        node = cmds[0] if len(cmds) == 1 and not negate else ("pipe", cmds, negate, both)
        return ("timed", node, timed == "posix") if timed else node
    def redirs(self):
        out = []
        while True:
            t, fd = self.peek(), None
            if t is not None and t[0] == "io":
                fd = t[1]
                self.i += 1
            o = self.op()
            if o not in ("<", ">", ">>", "<<", "<<-", "<<<", ">&", "<&", "&>", "&>>", ">|", "<>"):
                if fd is not None:
                    self.fail()
                return out
            self.i += 1
            t = self.peek()
            if t is None or t[0] != "w":
                self.fail()
            self.i += 1
            out.append((fd, "<<" if o == "<<-" else o, t[1]))
    def command(self):
        t = self.peek()
        if t is None:
            raise Incomplete()
        w, o, line = self.word(), self.op(), self.line()
        if t[0] == "a":
            self.i += 1
            return ("arith", t[1], self.redirs(), line)
        if o == "(":
            a = t[2]
            self.i += 1
            body = self.some(())
            if self.op() != ")":
                self.fail()
            self.i += 1
            inside = self.lex.s[a + 1:self.toks[self.i - 1][2]]
            return ("sub", body, self.redirs(), inside)
        if w == "{":
            self.i += 1
            body = self.some(("}",))
            self.expect("}")
            return ("group", body, self.redirs())
        if w == "if":
            self.i += 1
            clauses, orelse = [], None
            while True:
                cond = self.some(("then",))
                self.expect("then")
                clauses.append((cond, self.some(("elif", "else", "fi"))))
                if self.word() == "elif":
                    self.i += 1
                    continue
                if self.word() == "else":
                    self.i += 1
                    orelse = self.some(("fi",))
                self.expect("fi")
                return ("if", clauses, orelse, self.redirs())
        if w in ("while", "until"):
            self.i += 1
            cond = self.some(("do",))
            self.expect("do")
            body = self.some(("done",))
            self.expect("done")
            return ("loop", w == "until", cond, body, self.redirs())
        if w == "for":
            self.i += 1
            t = self.peek()
            if t is not None and t[0] == "a":  # for ((i = 0; i < 3; i++))
                self.i += 1
                three = (t[1].split(";") + ["", ""])[:3]
                if self.op() == ";":
                    self.i += 1
                self.blank()
                self.expect("do")
                body = self.some(("done",))
                self.expect("done")
                return ("cfor", three, body, self.redirs())
            var = self.word()
            if var is None or not is_name(var):
                self.fail()
            self.i += 1
            self.blank()
            words = None
            if self.word() == "in":
                self.i += 1
                words = []
                while self.peek() is not None and self.peek()[0] == "w":
                    words.append(self.peek()[1])
                    self.i += 1
            if self.op() == ";":
                self.i += 1
            self.blank()
            self.expect("do")
            body = self.some(("done",))
            self.expect("done")
            return ("for", var, words, body, self.redirs(), line)
        if w == "case":
            self.i += 1
            t = self.peek()
            if t is None or t[0] != "w":
                self.fail()
            subject = t[1]
            self.i += 1
            self.blank()
            self.expect("in")
            self.blank()
            arms = []
            while self.word() != "esac":
                if self.peek() is None:
                    raise Incomplete()
                if self.op() == "(":
                    self.i += 1
                pats = []
                while True:
                    t = self.peek()
                    if t is None or t[0] != "w":
                        self.fail()
                    pats.append(t[1])
                    self.i += 1
                    if self.op() != "|":
                        break
                    self.i += 1
                if self.op() != ")":
                    self.fail()
                self.i += 1
                body = self.list(("esac",))
                how = self.op() if self.op() in (";;", ";&", ";;&") else ";;"  # ;& the next one as well; ;;& the next one that fits as well
                if self.op() == how:
                    self.i += 1
                arms.append((pats, body, how))
                self.blank()
            self.i += 1
            return ("case", subject, arms, self.redirs(), line)
        if w == "[[":
            self.i += 1
            toks = []
            while self.word() != "]]":
                t = self.peek()
                if t is None:
                    raise Incomplete()
                if t[0] == "n":
                    self.i += 1
                    continue
                if toks and toks[-1] == [("l", "=~", 0)]:  # what follows =~ is one word up to the next blank, brackets and all
                    sub = Lexer(self.lex.s)
                    sub.i = t[2]
                    toks.append(sub.parts(" \t\n", 0))
                    while self.peek() is not None and self.peek()[2] < sub.i:
                        self.i += 1
                    continue
                toks.append(t[1])
                self.i += 1
            self.i += 1
            return ("cond", toks, self.redirs(), line)
        if w == "function" or (t[0] == "w" and w is not None and self.peek(1) is not None and self.peek(1)[0] == "o" and self.peek(1)[1] == "(" and self.peek(2) is not None
                               and self.peek(2)[0] == "o" and self.peek(2)[1] == ")"):
            a = t[2]
            if w == "function":
                self.i += 1
                w = self.word()
                if w is None:
                    self.fail()
            self.i += 1
            if self.op() == "(":
                self.i += 1
                if self.op() != ")":
                    self.fail()
                self.i += 1
            self.blank()
            body = self.command()
            return ("func", w, body, self.lex.s[a:self.toks[self.i - 1][3]])
        if w in ("then", "elif", "else", "fi", "do", "done", "esac", "}", "in", "]]") or (o is not None and o not in _REDIR):
            self.fail()
        return self.simple(self.line(True))
)py" R"py(    def simple(self, line):
        assigns, words, redirs = [], [], []
        while True:
            redirs += self.redirs()
            t = self.peek()
            if t is None or t[0] != "w":
                break
            parts = t[1]
            first = parts[0] if parts else None
            eq = first[1].find("=") if first is not None and first[0] == "l" and not first[2] else -1
            if not words and eq > 0:  # NAME=value, NAME+=value, NAME[3]=value, NAME=(a b c)
                name, index, adds = first[1][:eq], None, False
                if name.endswith("+"):
                    name, adds = name[:-1], True
                if name.endswith("]") and "[" in name:
                    name, index = name[:name.index("[")], name[name.index("[") + 1:-1]
                if is_name(name):
                    self.i += 1
                    rest = ([("l", first[1][eq + 1:], 0)] if first[1][eq + 1:] else []) + parts[1:]
                    nxt = self.peek()
                    if not rest and nxt is not None and nxt[0] == "o" and nxt[1] == "(" and nxt[2] == t[3]:
                        self.i += 1
                        assigns.append((name, index, adds, self.values(), True))
                    else:
                        assigns.append((name, index, adds, rest, False))
                    continue
            if words and eq > 0 and len(parts) == 1 and first[1][eq + 1:] == "" and _word(words[0]) in _DECLARE:  # declare NAME=( ... )
                nxt, name = self.peek(1), first[1][:eq]
                if nxt is not None and nxt[0] == "o" and nxt[1] == "(" and nxt[2] == t[3] and is_name(name.rstrip("+")):
                    self.i += 2
                    words.append([("arr", name.rstrip("+"), name.endswith("+"), self.values())])
                    continue
            words.append(parts)
            self.i += 1
        if not words and not assigns and not redirs:
            self.fail()
        return ("simple", assigns, words, redirs, line)
def parse(text, first=1, flat=False, aliases=None):  # first: the number of its first line; flat: all of it counts as that line; aliases: the words
    p = Parser(text, first, flat, aliases)           # that stand for others, where that is wanted
    tree = p.list()
    if p.peek() is not None:
        p.fail()
    return tree
)py", nullptr},
    {"_bashx", kPi, R"py(
import os, re, time, _core, _linux
from _bashp import unescape, is_name
# What the shell makes of a word before a command sees it: numbers worked out, patterns matched against names of files.
class Failed(Exception):  # the command cannot be carried out; what it says is the shell's message
    def __init__(self, text, status=1):
        self.text, self.status = text, status
        self.word, self.ends = False, False  # a word could not be worked out: the line is given up; and a script ends with that
class Discard(Exception):  # what is left of the line is not carried out (bash: after a word that could not be worked out)
    def __init__(self, status=1, ends=False):
        self.status, self.ends = status, ends
def _ending(text):  # a mistake with which a script ends: ${x:?}, a name without a value under set -u
    e = Failed(text)
    e.ends = True
    return e
_OPS = ("**=", "<<=", ">>=", "**", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=",
        "(", ")", "?", ":", ",", "+", "-", "*", "/", "%", "<", ">", "!", "~", "&", "|", "^", "=")
_SETS = ("=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "|=", "^=", "**=")
_LEVELS = (("||",), ("&&",), ("|",), ("^",), ("&",), ("==", "!="), ("<", "<=", ">", ">="), ("<<", ">>"), ("+", "-"), ("*", "/", "%"))
_DIGITS = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ@_"
_MARKS = " _-,;:!?.'\"()[]{}@*/\\&#%`^+<=>|~$"
def worded(sh, s):  # the key by which texts are put in order: names of files, lines for sort. A Raspberry Pi speaks en_GB.UTF-8, and glibc
    # orders that by the letters and digits alone first, whatever their case and whatever stands between them; then small letters before
    # capitals; then the other characters. With LC_ALL=C it is byte by byte.
    if (sh.var("LC_ALL") or sh.var("LC_COLLATE") or sh.var("LANG") or "C") in ("C", "POSIX", "C.UTF-8"):
        return ("", [], [], s)
    return ("".join([c.lower() for c in s if c.isalnum()]), [1 if c.isupper() else 0 for c in s if c.isalnum()],
            [1000 + ord(c) if c.isalnum() else _MARKS.find(c) for c in s], s)
def number(text, whole):  # what a number in the shell's arithmetic is worth: 10, 0x1f, 017, 2#101
    t = text.strip()
    sign = 1
    while t[:1] in ("-", "+") and len(t) > 1:
        sign, t = (-sign if t[0] == "-" else sign), t[1:]
    try:
        if "#" in t:
            base, digits = t.split("#", 1)
            base, v = int(base), 0
            for c in digits:
                d = _DIGITS.index(c) if base > 36 else int(c, 36)
                if d >= base:
                    raise ValueError()
                v = v * base + d
            return sign * v
        if t[:2] in ("0x", "0X"):
            return sign * int(t[2:], 16)
        if len(t) > 1 and t[0] == "0":
            return sign * int(t, 8)
        return sign * int(t)
    except (ValueError, IndexError):
        raise Failed("%s: value too great for base (error token is \"%s\")" % (whole, text.strip()))
def place(sh, index):  # the place in an array that this text stands for: ${a[$i]}, ${a[i+1]}
    if "$" in index:
        index = re.sub(r"\$\{?([A-Za-z_][A-Za-z0-9_]*|[0-9#?])\}?", lambda m: str(lookup(sh, m.group(1), None) or 0), index)
    return Sum(sh, index).value()
class Sum:  # one expression of $(( )), (( )), let, or the index of an array
    def __init__(self, sh, text, deep=0):
        self.sh, self.text, self.deep, self.toks, self.i, self.live = sh, text, deep, [], 0, True
        self.at = []  # where each of them begins in the text
        i, n = 0, len(text)
        while i < n:
            c = text[i]
            if c not in " \t\n":
                self.at.append(i)
            if c in " \t\n":
                i += 1
            elif c.isdigit():
                j = i
                while j < n and (text[j].isalnum() or text[j] in "#@_"):
                    j += 1
                self.toks.append(("n", text[i:j]))
                i = j
            elif c.isalpha() or c == "_":
                j = i
                while j < n and (text[j].isalnum() or text[j] == "_"):
                    j += 1
                name, index = text[i:j], None
                if text[j:j + 1] == "[":
                    k, deep_ = j, 0
                    while k < n:
                        deep_ += 1 if text[k] == "[" else -1 if text[k] == "]" else 0
                        if deep_ == 0:
                            break
                        k += 1
                    index, j = text[j + 1:k], k + 1
                self.toks.append(("v", name, index))
                i = j
            elif c == "$":  # $x inside an expression has been put in already; a lone $ is wrong
                raise Failed("%s: syntax error: operand expected (error token is \"%s\")" % (text.lstrip(), text[i:]))
            else:
                for o in _OPS:
                    if text.startswith(o, i):
                        break
                else:
                    raise Failed("%s: syntax error: operand expected (error token is \"%s\")" % (text.lstrip(), text[i:]))
                self.toks.append(("o", o))
                i += len(o)
    def op(self):
        t = self.toks[self.i] if self.i < len(self.toks) else None
        return t[1] if t is not None and t[0] == "o" else None
    def wrong(self, what="syntax error in expression"):  # (bash names what is left of the text from the last thing that it has read)
        rest = self.text[self.at[min(self.i, len(self.at) - 1)]:] if self.at else ""
        raise Failed("%s: %s (error token is \"%s\")" % (self.text.lstrip(), what, rest))
    def value(self):
        if not self.toks:
            return 0
        v = self.comma()
        if self.i < len(self.toks):
            self.wrong()
        return v
    def comma(self):
        v = self.assign()
        while self.op() == ",":
            self.i += 1
            v = self.assign()
        return v
    def assign(self):
        t = self.toks[self.i] if self.i < len(self.toks) else None
        nxt = self.toks[self.i + 1] if self.i + 1 < len(self.toks) else None
        if t is not None and t[0] == "v" and nxt is not None and nxt[0] == "o" and nxt[1] in _SETS:
            self.i += 2
            at = self.i
            right = self.assign()
            if nxt[1] != "=":
                right = self.two(nxt[1][:-1], self.get(t), right, self.at[at] if at < len(self.at) else None)
            self.put(t, right)
            return right
        return self.choice()
    def choice(self):
        c = self.binary(0)
        if self.op() != "?":
            return c
        self.i += 1
        was = self.live
        self.live = was and c != 0
        a = self.assign()
        if self.op() != ":":
            self.wrong("`:' expected for conditional expression")
        self.i += 1
        self.live = was and c == 0
        b = self.assign()
        self.live = was
        return a if c != 0 else b
    def binary(self, level):
        if level == len(_LEVELS):
            return self.power()
        v = self.binary(level + 1)
        while self.op() in _LEVELS[level]:
            o = self.op()
            self.i += 1
            if o in ("&&", "||"):  # the right side only counts if the left one leaves it open
                was = self.live
                self.live = was and ((v != 0) if o == "&&" else (v == 0))
                r = self.binary(level + 1)
                self.live = was
                v = 1 if ((v != 0 and r != 0) if o == "&&" else (v != 0 or r != 0)) else 0
            else:
                at = self.at[self.i] if self.i < len(self.at) else None
                v = self.two(o, v, self.binary(level + 1), at)
        return v
    def power(self):
        v = self.unary()
        if self.op() == "**":
            self.i += 1
            e = self.power()
            if e < 0:
                self.wrong("exponent less than 0")
            v = v ** e
        return v
    def unary(self):
        o = self.op()
        if o in ("!", "~", "-", "+"):
            self.i += 1
            v = self.unary()
            return (1 if v == 0 else 0) if o == "!" else ~v if o == "~" else -v if o == "-" else v
        if o in ("++", "--"):
            self.i += 1
            t = self.toks[self.i] if self.i < len(self.toks) else None
            if t is None or t[0] != "v":
                self.wrong("syntax error: operand expected")
            self.i += 1
            v = self.get(t) + (1 if o == "++" else -1)
            self.put(t, v)
            return v
        if o == "(":
            self.i += 1
            v = self.comma()
            if self.op() != ")":
                self.wrong("missing `)'")
            self.i += 1
            return v
        t = self.toks[self.i] if self.i < len(self.toks) else None
        if t is None or t[0] == "o":
            self.wrong("syntax error: operand expected")
        self.i += 1
        if t[0] == "n":
            return number(t[1], self.text)
        v = self.get(t)
        if self.op() in ("++", "--"):
            self.put(t, v + (1 if self.op() == "++" else -1))
            self.i += 1
        return v
)py" R"py(    def two(self, o, a, b, at=None):  # at: where the right side begins in the text
        if o in ("/", "%"):
            if b == 0:
                if not self.live:
                    return 0
                raise Failed("%s: division by 0 (error token is \"%s\")" % (self.text.lstrip(), self.text[at:] if at is not None else str(b)))
            q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)  # towards nought, as C does
            return q if o == "/" else a - q * b
        if o == "+": return a + b
        if o == "-": return a - b
        if o == "*": return a * b
        if o == "<<": return a << b
        if o == ">>": return a >> b
        if o == "&": return a & b
        if o == "|": return a | b
        if o == "^": return a ^ b
        if o == "**": return a ** b
        if o == "<": return 1 if a < b else 0
        if o == "<=": return 1 if a <= b else 0
        if o == ">": return 1 if a > b else 0
        if o == ">=": return 1 if a >= b else 0
        if o == "==": return 1 if a == b else 0
        return 1 if a != b else 0
    def get(self, t):
        v = self.sh.var(t[1])
        if t[2] is not None:
            k = Sum(self.sh, t[2], self.deep + 1).value()
            v = v[k] if isinstance(v, list) and -len(v) <= k < len(v) else None
        elif isinstance(v, list):
            v = v[0] if v else None
        if v is None or v == "":
            return 0
        s = str(v).strip()
        if s.lstrip("+-").isdigit() and not (len(s.lstrip("+-")) > 1 and s.lstrip("+-")[0] == "0"):
            return int(s)
        if self.deep > 40:
            raise Failed("%s: expression recursion level exceeded (error token is \"%s\")" % (self.text.lstrip(), s))
        return Sum(self.sh, s, self.deep + 1).value()  # the value of a variable may itself be a sum
    def put(self, t, v):
        if not self.live:
            return
        if t[2] is not None:
            self.sh.set_at(t[1], Sum(self.sh, t[2], self.deep + 1).value(), str(v))
        else:
            self.sh.set(t[1], str(v))
# ---- Patterns: * ? [a-z], as for the names of files
def has_glob(segments):
    for text, quoted in segments:
        if not quoted and ("*" in text or "?" in text or "[" in text):
            return True
    return False
def regex(segments, names=False):  # the pattern as an expression of re; names: * and ? stop at a slash
    out, some, one = "", (r"[^/]*" if names else r"[\s\S]*"), (r"[^/]" if names else r"[\s\S]")
    for text, quoted in segments:
        if quoted:
            out += re.escape(text)
            continue
        i, n = 0, len(text)
        while i < n:
            c = text[i]
            if c == "*":
                out += some
            elif c == "?":
                out += one
            elif c == "[":
                j = i + 1
                if text[j:j + 1] in ("!", "^"):
                    j += 1
                if text[j:j + 1] == "]":
                    j += 1
                while j < n and text[j] != "]":
                    j += 1
                if j >= n:
                    out += r"\["
                else:
                    body = text[i + 1:j]
                    neg = body[:1] in ("!", "^")
                    if neg:
                        body = body[1:]
                    for a, b in (("[:alpha:]", "a-zA-Z"), ("[:digit:]", "0-9"), ("[:alnum:]", "a-zA-Z0-9"), ("[:upper:]", "A-Z"), ("[:lower:]", "a-z"), ("[:space:]", " \\t\\n\\r"),
                                 ("[:punct:]", "!-/:-@\\[-`{-~"), ("[:xdigit:]", "0-9a-fA-F")):
                        body = body.replace(a, b)
                    out += "[" + ("^" if neg else "") + body.replace("\\", "\\\\").replace("\\\\t", "\\t").replace("\\\\n", "\\n").replace("\\\\r", "\\r").replace("\\\\[", "\\[") + "]"
                    i = j
            elif c == "\\" and i + 1 < n:
                out += re.escape(text[i + 1])
                i += 1
            else:
                out += re.escape(c)
            i += 1
    return out
def matches(segments, text, anycase=False):
    return re.fullmatch(regex(segments), text, re.I if anycase else 0) is not None
def trim(value, segments, op):  # ${x#p} ${x##p} ${x%p} ${x%%p}
    rx = re.compile(regex(segments) + r"\Z")
    n = len(value)
    if op == "#":
        order = range(0, n + 1)
    elif op == "##":
        order = range(n, -1, -1)
    elif op == "%":
        order = range(n, -1, -1)
    else:
        order = range(0, n + 1)
    for i in order:
        if op[0] == "#":
            if rx.match(value[:i]):
                return value[i:]
        elif rx.match(value[i:]):
            return value[:i]
    return value
def swap(value, segments, new, every):  # ${x/p/new} ${x//p/new}; new: [(text, quoted?)], and an & that is not quoted stands for what was found
    def put(found):
        return "".join([t if q else t.replace("&", found) for t, q in new])
    front = back = False
    if segments and not segments[0][1] and segments[0][0][:1] in ("#", "%"):
        front, back = segments[0][0][0] == "#", segments[0][0][0] == "%"
        segments = [(segments[0][0][1:], 0)] + segments[1:]
    rx = re.compile(regex(segments) + r"\Z")
    n, out, i = len(value), "", 0
    if front or back:
        for j in (range(n, -1, -1) if front else range(0, n + 1)):
            if rx.match(value[:j] if front else value[j:]):
                return put(value[:j]) + value[j:] if front else value[:j] + put(value[j:])
        return value
    while i <= n:
        hit = -1
        for j in range(n, i - 1, -1):
            if (j > i or n == 0) and rx.match(value[i:j]):
                hit = j
                break
        if hit < 0:
            out += value[i:i + 1]
            i += 1
            continue
        out += put(value[i:hit])
        if hit == i:  # (nothing at all was found here: the sign itself stays, and the search goes on behind it)
            out += value[i:i + 1]
            hit += 1
        i = hit
        if not every:
            return out + value[i:]
    return out
def _below(sh, here, base, only):  # all that lies under a folder, each with its path from base; only: the folders alone
    out = []
    try:
        names = os.listdir(here)
    except OSError:
        return out
    for name in names:
        if name.startswith(".") and "dotglob" not in sh.shopts:
            continue
        full = here.rstrip("/") + "/" + name
        folder = os.path.isdir(full)
        if folder or not only:
            out.append(base + name)
        if folder:
            out += _below(sh, full, base + name + "/", only)
    return out
def glob(segments, cwd, sh):  # the names of files that the pattern fits, in order; none: the pattern itself stays (nothing, after shopt -s nullglob)
    text = "".join([t for t, q in segments])
    if not has_glob(segments):
        return [text]
    none, deep = ([] if "nullglob" in sh.shopts else [text]), False
    pieces, cur = [], []  # the pattern, cut at its slashes
    for t, q in segments:
        parts = [t] if q else t.split("/")
        if q and "/" in t:
            parts = t.split("/")
        for k, p in enumerate(parts):
            if k > 0:
                pieces.append(cur)
                cur = []
            if p != "" or q:
                cur.append((p, q))
    pieces.append(cur)
    found = [""]
    if text.startswith("/"):
        found, pieces = ["/"], pieces[1:]
    for k, piece in enumerate(pieces):
        last, nxt = k == len(pieces) - 1, []
        plain = "".join([t for t, q in piece])
        if plain == "" and not last:
            continue
        for base in found:
            here = base if base.startswith("/") else (cwd.rstrip("/") + "/" + base if base else cwd)
            if plain == "**" and "globstar" in sh.shopts and not [1 for t, q in piece if q]:  # ** : every folder below as well
                deep = True
                nxt += (([base] if base else []) + _below(sh, here, base, False)) if last else ([base] + [x + "/" for x in _below(sh, here, base, True)])
                continue
            if not has_glob(piece):
                path = here.rstrip("/") + "/" + plain
                if plain == "" or os.path.exists(path):
                    nxt.append(base + plain + ("" if last else "/"))
                continue
            try:
                names = sorted(os.listdir(here), key=lambda n: worded(sh, n))
            except OSError:
                continue
            rx = re.compile(regex(piece, True) + r"\Z", re.I if "nocaseglob" in sh.shopts else 0)
            hidden = piece and not piece[0][1] and piece[0][0][:1] == "." or (piece and piece[0][1] and piece[0][0][:1] == ".")
            for name in names:
                if name.startswith(".") and not hidden and "dotglob" not in sh.shopts:
                    continue
                if rx.match(name) and (last or os.path.isdir(here.rstrip("/") + "/" + name)):
                    nxt.append(base + name + ("" if last else "/"))
        found = nxt
        if not found:
            return none
    if deep:
        found = sorted(found, key=lambda n: worded(sh, n))
    return found if found else none
# ---- {a,b} and {1..5}
)py" R"py(def _group(text):  # the first pair of braces that stands for several words: (where it opens, where it closes, its alternatives)
    i = 0
    while True:
        i = text.find("{", i)
        if i < 0:
            return None
        deep, j, commas, alts, a = 0, i, False, [], i + 1
        while j < len(text):
            c = text[j]
            if c == "{":
                deep += 1
            elif c == "}":
                deep -= 1
                if deep == 0:
                    break
            elif c == "," and deep == 1:
                alts.append(text[a:j])
                a, commas = j + 1, True
            j += 1
        if j >= len(text):
            return None
        body = text[i + 1:j]
        if commas:
            return i, j, alts + [text[a:j]]
        m = re.fullmatch(r"(-?\d+)\.\.(-?\d+)(?:\.\.(-?\d+))?", body)
        if m:
            lo, hi, step = int(m.group(1)), int(m.group(2)), abs(int(m.group(3))) if m.group(3) else 1
            step = step or 1
            wide = max(len(m.group(1).lstrip("-")), len(m.group(2).lstrip("-"))) if (m.group(1).lstrip("-")[:1] == "0" and len(m.group(1).lstrip("-")) > 1) or (m.group(2).lstrip("-")[:1] == "0" and len(m.group(2).lstrip("-")) > 1) else 0
            seq = range(lo, hi + 1, step) if lo <= hi else range(lo, hi - 1, -step)
            return i, j, [("-" if v < 0 else "") + str(abs(v)).zfill(wide) for v in seq]
        m = re.fullmatch(r"([a-zA-Z])\.\.([a-zA-Z])(?:\.\.(-?\d+))?", body)
        if m:
            lo, hi, step = ord(m.group(1)), ord(m.group(2)), (abs(int(m.group(3))) if m.group(3) else 1) or 1
            return i, j, [chr(v) for v in (range(lo, hi + 1, step) if lo <= hi else range(lo, hi - 1, -step))]
        i += 1
def braces(parts):  # one word, as the parser gives it, becomes several
    for k, p in enumerate(parts):
        if p[0] != "l" or p[2] or "{" not in p[1]:
            continue
        g = _group(p[1])
        if g is None:
            continue
        out = []
        for alt in g[2]:
            mid = p[1][:g[0]] + alt + p[1][g[1] + 1:]
            out += braces(parts[:k] + ([("l", mid, 0)] if mid else []) + parts[k + 1:])
        return out
    return [parts]
# ---- What a word stands for
def lookup(sh, name, index):
    if name == "?":
        return str(sh.status)
    if name == "$" or name == "BASHPID":
        return str(sh.pid)
    if name == "!":
        return str(sh.last) if sh.last else ""
    if name == "#":
        return str(len(sh.params))
    if name == "-":
        keys = sh.keys or sh.born
        all_ = set([o for o in sh.opts if len(o) == 1]) | set("himBH" if keys else "hB")  # ($-: small letters, capitals, and s for a shell at the keys)
        all_ -= set([o[1] for o in sh.opts if len(o) == 2 and o[0] == "!"])  # (those that were switched off)
        return "".join(sorted([o for o in all_ if o.islower()])) + "".join(sorted([o for o in all_ if o.isupper()])) + ("s" if keys else "")
    if name in ("@", "*"):
        return list(sh.params)
    if name.isdigit():
        k = int(name)
        return sh.name if k == 0 else (sh.params[k - 1] if k <= len(sh.params) else None)
    v = sh.var(name)
    if index is not None:
        if index in ("@", "*"):
            return [x for x in v if x is not None] if isinstance(v, list) else ([] if v is None else [v])
        k = place(sh, index)
        if isinstance(v, list):
            return v[k] if -len(v) <= k < len(v) else None
        return v if k == 0 else None
    if isinstance(v, list):
        return v[0] if v else None
    return v
def param(sh, p, io):  # a text, a list of texts (all the arguments, all of an array), or None
    try:
        return _param(sh, p, io)
    except Failed as e:  # (${x:?}, a place that cannot be worked out ...: the whole word cannot, and bash gives the line up)
        e.word = True
        raise
def _worked(sh, p, io):  # $(( )): the sum inside a word
    try:
        return Sum(sh, text(sh, sh.inner(p[1]), io)).value()
    except Failed as e:
        e.word = True
        raise
def _param(sh, p, io):
    name, index, op, arg = p[1], p[2], p[3], p[4]
    if name[:1].isdigit() and not name.isdigit():  # ${9x}
        raise Failed("${" + name + "}: bad substitution")
    if op == "keys":
        v = sh.var(name)
        return [str(k) for k, x in enumerate(v) if x is not None] if isinstance(v, list) else ([] if v is None else ["0"])
    if op == "names":
        return sorted([k for k in sh.vars if k.startswith(name) and k[:1] != "\x01"])
    if op == "ref":
        to = lookup(sh, name, None)
        if to is None or to == "" or isinstance(to, list):
            raise Failed(name + ": invalid indirect expansion")
        at = None
        if to.endswith("]") and "[" in to:
            to, at = to[:-1].split("[", 1)
        if not (to.isdigit() or to in ("@", "*", "#", "?") or (to.replace("_", "a").isalnum() and not to[0].isdigit())):
            raise Failed(to + ": invalid variable name")
        return lookup(sh, to, at)
    v = lookup(sh, name, index)
    many = isinstance(v, list)
    if op is None:
        if v is None and "u" in sh.opts and name not in ("@", "*"):
            raise _ending(name + ": unbound variable")
        return v
    if op == "len":
        return str(len(v)) if many else str(len(v or ""))
    if op in (":-", "-", ":=", "=", ":+", "+", ":?", "?"):
        none = v is None or (many and not v) or (op[0] == ":" and (v == "" or (many and "".join(v) == "")))
        kind = op[-1]
        if kind == "+":
            return None if none else text(sh, arg, io)
        if not none:
            return v
        if kind == "-":
            return text(sh, arg, io)
        if kind == "=":
            t = text(sh, arg, io)
            sh.set(name, t)
            return t
        raise _ending(name + ": " + (text(sh, arg, io) or "parameter null or not set"))
    if v is None:
        v = ""
    def each(f):
        return [f(x) for x in v] if many else f(v)
    if op in ("#", "##", "%", "%%"):
        segs = pattern(sh, arg, io)
        return each(lambda x: trim(x, segs, op))
    if op in ("/", "//"):
        segs, new = pattern(sh, arg[0], io), pattern(sh, arg[1], io)
        return each(lambda x: swap(x, segs, new, op == "//"))
    if op[0] in "^,~":  # capitals, small letters, the other of the two: for the first sign or for all, and only where the pattern fits
        segs = pattern(sh, arg, io)
        rx = re.compile(regex(segs) + r"\Z") if "".join([t for t, q in segs]) != "" else None
        def turn(c):
            if rx is not None and not rx.match(c):
                return c
            return c.upper() if op[0] == "^" or (op[0] == "~" and c.islower()) else c.lower()
        return each(lambda x: "".join([turn(c) for c in x]) if len(op) == 2 else turn(x[:1]) + x[1:])
    if op == ":":
        bits = arg.split(":")
        off = Sum(sh, bits[0]).value() if bits[0].strip() else 0
        count = Sum(sh, bits[1]).value() if len(bits) > 1 and bits[1].strip() else None
        if many:
            if name in ("@", "*"):  # the arguments count from 1, and 0 is the name of the program
                v, off = [sh.name] + v, off
            else:  # (of an array: those from this place on, whatever places have no value)
                raw = sh.var(name)
                raw = raw if isinstance(raw, list) else v
                off = max(0, len(raw) + off) if off < 0 else off
                v, off = [x for k, x in enumerate(raw) if x is not None and k >= off], 0
            off = max(0, len(v) + off) if off < 0 else off
            return v[off:] if count is None else v[off:off + max(0, count)]
        off = max(0, len(v) + off) if off < 0 else off
        if count is None:
            return v[off:]
        return v[off:off + count] if count >= 0 else v[off:len(v) + count]
    return v
def home(sh, t):  # ~ and ~name at the front of a word
    if t[:1] != "~":
        return t
    k = t.find("/")
    who, rest = (t[1:], "") if k < 0 else (t[1:k], t[k:])
    if who == "":
        return (sh.var("HOME") or "/home/pi") + rest
    if who == "root":
        return "/root" + rest
    if who == "pi":
        return "/home/pi" + rest
    if who == "+":
        return sh.cwd + rest
    return t
def text(sh, parts, io, assigned=False):  # the whole word as one text: nothing is split, no names of files are looked for
    out = ""
    for k, p in enumerate(parts):
        kind = p[0]
        if kind == "l":
            t = p[1]
            if not p[2]:
                if k == 0:
                    t = home(sh, t)
                if assigned and ":~" in t:
                    t = ":".join([home(sh, x) if n > 0 else x for n, x in enumerate(t.split(":"))])
            out += t
        elif kind == "v":
            v = param(sh, p, io)
            if isinstance(v, list):
                v = ((sh.var("IFS") or " \t\n")[:1] if sh.var("IFS") is not None else " ").join(v) if p[1] == "*" or p[2] == "*" else " ".join(v)
            out += v or ""
        elif kind == "c":
            out += sh.capture(p[1], io, p[3] if len(p) > 3 else None)
        elif kind == "ps":
            out += sh.psub(p[1], p[2], io)
        else:
            out += str(_worked(sh, p, io))
    return out
)py" R"py(def pattern(sh, parts, io):  # the word as a pattern: what was quoted stands for itself
    out = []
    for k, p in enumerate(parts):
        kind = p[0]
        if kind == "l":
            out.append((home(sh, p[1]) if k == 0 and not p[2] else p[1], p[2]))
        elif kind == "v":
            v = param(sh, p, io)
            if isinstance(v, list):
                v = " ".join(v)
            out.append((v or "", p[5]))
        elif kind == "c":
            out.append((sh.capture(p[1], io, p[3] if len(p) > 3 else None), p[2]))
        elif kind == "ps":
            out.append((sh.psub(p[1], p[2], io), 1))
        else:
            out.append((str(_worked(sh, p, io)), 1))
    return out
STASH, _STASHED = {}, [0]  # the values of declare NAME=( ... ) on their way to that command: it is given NAME= and the number here
_DECLARE = ("declare", "typeset", "local", "export", "readonly")
def fields(sh, words, io):  # the words of a command as it is given to it
    out = []
    ifs = sh.var("IFS")
    ifs = " \t\n" if ifs is None or isinstance(ifs, list) else ifs
    declares = bool(words) and len(words[0]) == 1 and words[0][0][0] == "l" and not words[0][0][2] and words[0][0][1] in _DECLARE
    for parts in words:
        if len(parts) == 1 and parts[0][0] == "arr":
            _STASHED[0] += 1
            STASH[_STASHED[0]] = fields(sh, parts[0][3], io)
            out.append("%s%s=\x01%d" % (parts[0][1], "+" if parts[0][2] else "", _STASHED[0]))
            continue
        if declares and out and parts and parts[0][0] == "l" and not parts[0][2]:  # declare NAME=$value: the value is not cut into words
            eq = parts[0][1].find("=")
            if eq > 0 and is_name(parts[0][1][:eq].rstrip("+")):
                out.append(parts[0][1][:eq + 1] + text(sh, ([("l", parts[0][1][eq + 1:], 0)] if parts[0][1][eq + 1:] else []) + list(parts[1:]), io, True))
                continue
        for word in braces(parts):
            res, cur, has, gone = [], [], [False], [False]
            def push():  # ("$@" without any arguments is no word at all, not an empty one)
                if (cur or has[0]) and not (gone[0] and "".join([t for t, q in cur]) == ""):
                    res.append(list(cur))
                del cur[:]
                has[0] = gone[0] = False
            def loose(t):  # it is cut where the separators are
                if t == "":
                    return
                if ifs == "":
                    cur.append((t, 0))
                    return
                blank = "".join([c for c in ifs if c in " \t\n"])
                hard = "".join([c for c in ifs if c not in " \t\n"])
                if hard:
                    t = t.strip(blank) if blank else t
                    bits = re.split("[" + re.escape(hard) + "]" if not blank else "[" + re.escape(blank) + "]*[" + re.escape(hard) + "][" + re.escape(blank) + "]*|[" + re.escape(blank) + "]+", t)
                    if bits and bits[-1] == "":
                        bits = bits[:-1]
                    for n, b in enumerate(bits):
                        if n > 0:
                            push()
                        cur.append((b, 0))
                        has[0] = True
                    return
                bits = t.split()
                if t[0] in blank:
                    push()
                for n, b in enumerate(bits):
                    if n > 0:
                        push()
                    cur.append((b, 0))
                if t[-1] in blank and bits:
                    push()
            for k, p in enumerate(word):
                kind = p[0]
                if kind == "l":
                    t = home(sh, p[1]) if k == 0 and not p[2] else p[1]
                    if t != "" or p[2]:
                        cur.append((t, 1 if p[2] or t != p[1] else 0))
                    if p[2]:
                        has[0] = True
                    continue
                quoted = p[5] if kind == "v" else p[2]
                if kind == "v":
                    v = param(sh, p, io)
                elif kind == "c":
                    v = sh.capture(p[1], io, p[3] if len(p) > 3 else None)
                elif kind == "ps":
                    v = sh.psub(p[1], p[2], io)
                else:
                    v = str(_worked(sh, p, io))
                if isinstance(v, list):
                    if p[1] == "*" or p[2] == "*":  # "$*": all of them as one word
                        v = (ifs[:1] if quoted else " ").join(v)
                    elif quoted:  # "$@": each a word of its own
                        gone[0] = gone[0] or not v
                        for n, x in enumerate(v):
                            if n > 0:
                                push()
                            cur.append((x, 1))
                            has[0] = True
                        continue
                    else:
                        for n, x in enumerate(v):
                            if n > 0:
                                push()
                            loose(x)
                        continue
                if v is None:
                    v = ""
                if quoted:
                    cur.append((v, 1))
                    has[0] = True
                else:
                    loose(v)
            push()
            for f in res:
                out += glob(f, sh.cwd, sh) if "f" not in sh.opts else ["".join([t for t, q in f])]
    return out
# ---- What the parts of the shell hand to each other
class Exit(Exception):  # exit: the shell ends, or the script, or what stands in brackets
    def __init__(self, status):
        self.status = status
class Return(Exception):  # return: the function ends, or the file that was read in
    def __init__(self, status):
        self.status = status
class Break(Exception):  # break and continue
    def __init__(self, levels, again):
        self.levels, self.again = levels, again
class IO:  # where a command reads from, and where what it says goes
    def __init__(self, inp, out, err, errfd, joined=False):
        self.inp = inp        # a Source
        self.out = out        # the stream that takes what the command gives out; None: somebody in the shell takes it
        self.err = err        # a function for what it says of mistakes
        self.errfd = errfd    # the stream behind that function; None: it joins what the command gives out
        self.joined = joined
        self.held = None      # a list, in a shell of its own: what it says of mistakes after exec 2>&1, until it is given out
class Source:  # readline() gives "" at the end
    def readline(self):
        return ""
    def unread(self, text):  # the end of what was read last is to be read again (read -n, read -d); what was typed cannot be
        pass
    def lines(self):
        while True:
            s = self.readline()
            if s == "":
                return
            yield s
    def read(self):
        return "".join(list(self.lines()))
    def close(self):
        pass
class Text(Source):  # a text that is all there: a file, a here-document
    def __init__(self, text):
        self.text, self.at = text, 0
    def readline(self):
        if self.at >= len(self.text):
            return ""
        k = self.text.find("\n", self.at)
        k = len(self.text) if k < 0 else k + 1
        s = self.text[self.at:k]
        self.at = k
        return s
    def read(self):
        s = self.text[self.at:]
        self.at = len(self.text)
        return s
    def unread(self, text):
        self.at -= len(text)
class Terminal(Source):  # the shell's own input: what is typed, or what it was given instead
    def readline(self, shown=True):  # (shown: the terminal shows it as it is typed. read -s does not want that.)
        return _core.typed(-1, True, shown)
def step(gen, root):  # the next piece of what a command gives out, while the system takes it for the one that runs it
    was = _linux.root(root)
    try:
        return next(gen)
    finally:
        _linux.root(was)
def rooted(gen, root=True):  # what a command gives out, all of it run as root (sudo)
    while True:
        try:
            piece = step(gen, root)
        except StopIteration as e:
            return e.value
        yield piece
class Flow(Source):  # what another command gives out, as it comes
    def __init__(self, gen, root=False):
        self.gen, self.q, self.k, self.tail, self.over, self.status, self.root = gen, [], 0, "", False, 0, root
    def more(self):
        if self.over:
            return False
        try:
            chunk = step(self.gen, self.root)
        except StopIteration as e:
            self.over, self.status = True, e.value or 0
            return False
        if self.k >= len(self.q):
            self.q, self.k = [], 0
        bits = (self.tail + chunk).splitlines(True)
        self.tail = bits.pop() if bits and not bits[-1].endswith("\n") else ""
        self.q += bits
        return True
)py" R"py(    def readline(self):
        while self.k >= len(self.q):
            if not self.more():
                s, self.tail = self.tail, ""
                return s
        self.k += 1
        return self.q[self.k - 1]
    def unread(self, text):
        self.q, self.k = text.splitlines(True) + self.q[self.k:], 0
    def chunk(self):  # all that is there, or the next that comes; "" at the end
        while self.k >= len(self.q) and self.tail == "":
            if not self.more():
                break
        s = "".join(self.q[self.k:]) + self.tail
        self.q, self.k, self.tail = [], 0, ""
        return s
    def read(self):
        while self.more():
            pass
        return self.chunk()
    def close(self):
        if not self.over:
            self.over = True
            was = _linux.root(self.root)
            try:
                self.gen.close()
            finally:
                _linux.root(was)
    def finish(self):  # whoever read it has gone: it runs on until it has something to give out, and nobody takes that
        if self.over:
            return
        try:
            step(self.gen, self.root)
        except StopIteration as e:
            self.over, self.status = True, e.value or 0
            return
        self.status = 141
        self.close()
def why(e):  # what went wrong with a file, as the system's tools say it
    s = str(e)
    if s.startswith("[Errno"):
        s = s[s.find("]") + 2:]
    k = s.find(": '")
    return s[:k] if k > 0 else s
def quote(s):  # a word as the shell would have to be given it
    if s != "" and re.fullmatch(r"[A-Za-z0-9_@%+=:,./-]+", s):
        return s
    return "'" + s.replace("'", "'\\''") + "'"
# ---- For the commands that are programs of their own on a real computer
_UNIT = {"sec": 1, "second": 1, "min": 60, "minute": 60, "hour": 3600, "day": 86400, "week": 604800, "fortnight": 1209600}
_MONTH = ("jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec")
_DAY = ("mon", "tue", "wed", "thu", "fri", "sat", "sun")
def stamp(y, mo, d, h=0, mi=0, s=0):  # the seconds since 1970 of a day and a time of day
    y, mo = y + (mo - 1) // 12, (mo - 1) % 12 + 1
    y -= 1 if mo <= 2 else 0
    era = y // 400
    yoe = y - era * 400
    doy = (153 * (mo + (-3 if mo > 2 else 9)) + 2) // 5 + d - 1
    return (era * 146097 + yoe * 365 + yoe // 4 - yoe // 100 + doy - 719468) * 86400 + h * 3600 + mi * 60 + s
def when(text, now):  # the moment that "2026-03-01 10:00", "tomorrow" or "2 days ago" means, in seconds since 1970; None: that is not a date
    s = re.sub(r"(\d{4}-\d\d-\d\d)t(\d)", r"\1 \2", text.strip().lower())
    m = re.fullmatch(r"@(-?\d+)(\.\d*)?", s)
    if m:
        return int(m.group(1))
    t = time.gmtime(int(now))
    y, mo, d, clock, shift, months = t[0], t[1], t[2], None, 0, 0
    words = [w.replace(" ", "") for w in re.findall(r"\d{4}-\d{1,2}-\d{1,2}|\d{1,2}/\d{1,2}/\d{4}|\d{1,2}:\d{2}(?::\d{2})?|[+-] *\d+|\d+|[a-z]+|\S", s)]
    i = 0
    while i < len(words):
        w = words[i]
        nxt = words[i + 1] if i + 1 < len(words) else ""
        i += 1
        if re.fullmatch(r"\d{4}-\d{1,2}-\d{1,2}", w):
            y, mo, d = [int(x) for x in w.split("-")]
            clock = clock or (0, 0, 0)
        elif re.fullmatch(r"\d{1,2}/\d{1,2}/\d{4}", w):
            mo, d, y = [int(x) for x in w.split("/")]
            clock = clock or (0, 0, 0)
        elif ":" in w and w[0].isdigit():
            p = [int(x) for x in w.split(":")]
            clock = (p[0], p[1], p[2] if len(p) > 2 else 0)
            if nxt in ("am", "pm"):
                clock, i = (clock[0] % 12 + (12 if nxt == "pm" else 0), clock[1], clock[2]), i + 1
        elif w in ("now", "today", "utc", "gmt", "z", "at", "on", ",", "."):
            pass
        elif w in ("yesterday", "tomorrow"):
            shift += 86400 if w == "tomorrow" else -86400
        elif w in ("midnight", "noon"):
            clock = (0 if w == "midnight" else 12, 0, 0)
        elif w in ("next", "last", "this", "a", "an") or re.fullmatch(r"[+-]?\d+", w):
            n = 1 if w in ("next", "a", "an") else -1 if w == "last" else 0 if w == "this" else int(w)
            unit = nxt[:-1] if len(nxt) > 3 and nxt.endswith("s") else nxt
            if unit in _UNIT or unit in ("month", "year"):
                i += 1
                if i < len(words) and words[i] == "ago":
                    n, i = -n, i + 1
                if unit in _UNIT:
                    shift += n * _UNIT[unit]
                else:
                    months += n * (12 if unit == "year" else 1)
            elif nxt[:3] in _DAY and w in ("next", "last", "this"):  # next friday
                to = (_DAY.index(nxt[:3]) - t[6]) % 7
                shift += ((to or 7) if w == "next" else (to or 7) - 7 if w == "last" else to) * 86400
                clock, i = (0, 0, 0), i + 1
            elif nxt[:3] in _MONTH and w.isdigit():  # 1 Jan 2026
                d, mo, i = int(w), _MONTH.index(nxt[:3]) + 1, i + 1
                if i < len(words) and re.fullmatch(r"\d{4}", words[i]):
                    y, i = int(words[i]), i + 1
                clock = clock or (0, 0, 0)
            else:
                return None
        elif w[:3] in _MONTH and w.isalpha():  # Jan 1, 2026
            mo = _MONTH.index(w[:3]) + 1
            if nxt.isdigit() and len(nxt) <= 2:
                d, i = int(nxt), i + 1
                if i < len(words) and words[i] == ",":
                    i += 1
                if i < len(words) and re.fullmatch(r"\d{4}", words[i]):
                    y, i = int(words[i]), i + 1
            clock = clock or (0, 0, 0)
        elif w[:3] in _DAY and w.isalpha():  # friday: the one that comes
            shift += (_DAY.index(w[:3]) - t[6]) % 7 * 86400
            clock = (0, 0, 0)
        elif w in _UNIT or w in ("month", "year"):  # "day" alone: one of them
            if w in _UNIT:
                shift += _UNIT[w]
            else:
                months += 12 if w == "year" else 1
        else:
            return None
    clock = clock or (t[3], t[4], t[5])
    return stamp(y, mo + months, d, clock[0], clock[1], clock[2]) + shift
def options(name, args, flags, valued="", longs=None):  # ({letter: True or its value}, the other words)
    got, rest, i = {}, [], 0
    while i < len(args):
        a = args[i]
        if a == "--":
            rest += args[i + 1:]
            break
        if a.startswith("--") and len(a) > 2:
            k, eq, v = a.partition("=")
            short = (longs or {}).get(k)
            if short is None:
                raise Failed("%s: unrecognized option '%s'\nTry '%s --help' for more information." % (name, k, name), 2)
            if short in valued:
                if not eq:
                    i += 1
                    if i >= len(args):
                        raise Failed("%s: option '%s' requires an argument\nTry '%s --help' for more information." % (name, k, name), 2)
                    v = args[i]
                got[short] = v
                got["+" + short] = got.get("+" + short, []) + [v]  # (all of them, if it was given several times)
            else:
                got[short] = True
        elif a.startswith("-") and len(a) > 1:
            j = 1
            while j < len(a):
                c = a[j]
                if c in valued:
                    v = a[j + 1:]
                    if v == "":
                        i += 1
                        if i >= len(args):
                            raise Failed("%s: option requires an argument -- '%s'\nTry '%s --help' for more information." % (name, c, name), 2)
                        v = args[i]
                    got[c] = v
                    got["+" + c] = got.get("+" + c, []) + [v]
                    break
                if c not in flags:
                    raise Failed("%s: invalid option -- '%s'\nTry '%s --help' for more information." % (name, c, name), 2)
                got[c] = True
                j += 1
        else:
            rest.append(a)
        i += 1
    return got, rest
def feed(sh, io, name, files, bad):  # the lines of these files one after the other; without files, what comes in. bad[0] counts those that cannot be read.
    for f in (files or ["-"]):
        if f == "-":
            for l in io.inp.lines():
                yield l
            continue
        try:
            text = sh.slurp(sh.path(f))
        except UnicodeDecodeError:
            io.err("%s: %s: binary file\n" % (name, f))
            bad[0] += 1
            continue
        except OSError as e:
            io.err(_CANNOT.get(name, "%s: %s: %s\n") % (name, f, why(e)))
            bad[0] += 1
            continue
        for l in text.splitlines(True):
            yield l
_CANNOT = {"head": "%s: cannot open '%s' for reading: %s\n", "tail": "%s: cannot open '%s' for reading: %s\n", "tac": "%s: failed to open '%s' for reading: %s\n",
           "sort": "%s: cannot read: %s: %s\n"}  # (each says it in its own words)
)py" R"py(def whole(name, text, what="invalid number"):
    try:
        return int(text)
    except ValueError:
        raise Failed("%s: %s: \u2018%s\u2019" % (name, what, text), 1)
)py", nullptr},
    {"_bashb", kPi, R"py(
import sys, os, time, re, json, _core, _linux
import _bashp, _bashx, _bashj, _bashc
from _bashp import parse, Incomplete, Wrong, is_name, unescape
from _bashx import Failed, Discard, Exit, Return, Break, IO, Text, Terminal, why, quote, rooted
from _bashj import b_jobs, b_fg, b_wait, b_disown, b_kill, b_trap  # (jobs and signals)
# The commands that are parts of the shell itself: they change what it knows, which a program of its own could not.
# Each is a function of (shell, words, io) that gives what it ended with, or (that, what it printed), or a generator of pieces.
def _file_test(sh, op, arg):
    path = sh.path(arg)
    if op in ("-e", "-a"):
        return os.path.exists(path)
    if op == "-f":
        return os.path.isfile(path)
    if op == "-d":
        return os.path.isdir(path)
    if op == "-s":
        return os.path.isfile(path) and os.stat(path)[6] > 0
    if op == "-r":
        return os.access(path, 4)
    if op == "-w":
        return os.access(path, 2)
    if op == "-x":
        return os.access(path, 1)
    if op in ("-L", "-h", "-p", "-S", "-b", "-c"):
        return op == "-c" and path in ("/dev/null", "/dev/tty", "/dev/zero", "/dev/urandom", "/dev/random")
    return None
def _unary(sh, op, arg):
    if op == "-z":
        return arg == ""
    if op == "-n":
        return arg != ""
    if op == "-v":
        return sh.var(arg) is not None
    if op == "-t":
        return arg in ("0", "1", "2") and sh.keys
    r = _file_test(sh, op, arg)
    if r is None:
        raise Failed("%s: unary operator expected" % op, 2)
    return r
def _whole(sh, s, sums):
    try:
        return _bashx.Sum(sh, s).value() if sums else int(s.strip())
    except ValueError:
        raise Failed("%s: integer expression expected" % s, 2)
def _binary(sh, a, op, b, sums=False):
    if op in ("=", "=="):
        return a == b
    if op == "!=":
        return a != b
    if op == "<":
        return a < b
    if op == ">":
        return a > b
    if op in ("-eq", "-ne", "-lt", "-le", "-gt", "-ge"):
        x, y = _whole(sh, a, sums), _whole(sh, b, sums)
        return {"-eq": x == y, "-ne": x != y, "-lt": x < y, "-le": x <= y, "-gt": x > y, "-ge": x >= y}[op]
    if op in ("-nt", "-ot"):
        pa, pb = sh.path(a), sh.path(b)
        if not os.path.exists(pa) or not os.path.exists(pb):
            return os.path.exists(pa if op == "-nt" else pb) and not os.path.exists(pb if op == "-nt" else pa)
        ta, tb = os.stat(pa)[8], os.stat(pb)[8]
        return ta > tb if op == "-nt" else ta < tb
    if op == "-ef":
        return sh.path(a) == sh.path(b) and os.path.exists(sh.path(a))
    raise Failed("%s: binary operator expected" % op, 2)
_TWO = ("=", "==", "!=", "<", ">", "-eq", "-ne", "-lt", "-le", "-gt", "-ge", "-nt", "-ot", "-ef")
class Test:  # test and [ : the words are there already
    def __init__(self, sh, args):
        self.sh, self.a, self.i = sh, args, 0
    def value(self):
        if not self.a:
            return False
        v = self.either()
        if self.i < len(self.a):
            raise Failed("test: too many arguments", 2)
        return v
    def peek(self):
        return self.a[self.i] if self.i < len(self.a) else None
    def either(self):
        v = self.both()
        while self.peek() == "-o":
            self.i += 1
            w = self.both()
            v = v or w
        return v
    def both(self):
        v = self.one()
        while self.peek() == "-a" and self.i + 1 < len(self.a):
            self.i += 1
            w = self.one()
            v = v and w
        return v
    def one(self):
        a, left = self.a, len(self.a) - self.i
        t = self.peek()
        if t is None:
            raise Failed("test: argument expected", 2)
        if left >= 3 and a[self.i + 1] in _TWO:
            self.i += 3
            return _binary(self.sh, t, a[self.i - 2], a[self.i - 1])
        if t == "!" and left >= 2:
            self.i += 1
            return not self.one()
        if t == "(" and left >= 3:
            self.i += 1
            v = self.either()
            if self.peek() != ")":
                raise Failed("test: `)' expected", 2)
            self.i += 1
            return v
        if t.startswith("-") and len(t) == 2 and left >= 2 and a[self.i + 1] not in ("-a", "-o"):
            self.i += 2
            return _unary(self.sh, t, a[self.i - 1])
        self.i += 1
        return t != ""
class Cond:  # [[ ... ]] : the words are still as they were written, so that a pattern can be told from a text
    def __init__(self, sh, toks, io):
        self.sh, self.t, self.i, self.io = sh, toks, 0, io
    def value(self):
        v = self.either()
        if self.i < len(self.t):
            raise Failed("conditional binary operator expected", 2)
        return v
    def peek(self):
        return self.t[self.i] if self.i < len(self.t) else None
    def plain(self, k=0):  # the word there, if nothing of it was quoted
        t = self.t[self.i + k] if self.i + k < len(self.t) else None
        if isinstance(t, str):
            return t
        if t is not None and len(t) == 1 and t[0][0] == "l" and not t[0][2]:
            return t[0][1]
        return None
    def either(self):
        v = self.both()
        while self.peek() == "||":
            self.i += 1
            w = self.both()
            v = v or w
        return v
    def both(self):
        v = self.one()
        while self.peek() == "&&":
            self.i += 1
            w = self.one()
            v = v and w
        return v
    def one(self):
        w = self.plain()
        if self.peek() is None:
            raise Failed("unexpected argument to conditional unary operator", 2)
        if w == "!":
            self.i += 1
            return not self.one()
        if w == "(":
            self.i += 1
            v = self.either()
            if self.peek() != ")":
                raise Failed("expected `)'", 2)
            self.i += 1
            return v
        nxt = self.plain(1)
        if w is not None and w.startswith("-") and len(w) == 2 and self.i + 1 < len(self.t) and nxt not in _TWO + ("=~", "&&", "||", ")"):
            self.i += 2
            return _unary(self.sh, w, _bashx.text(self.sh, self.t[self.i - 1], self.io))
        left = _bashx.text(self.sh, self.t[self.i], self.io)
        self.i += 1
        op = self.plain()
        if op in ("=", "==", "!="):
            self.i += 2
            ok = _bashx.matches(_bashx.pattern(self.sh, self.t[self.i - 1], self.io), left, "nocasematch" in self.sh.shopts)
            return ok if op != "!=" else not ok
        if op == "=~":
            self.i += 2
            right = self.t[self.i - 1]
            rx = "".join([re.escape(t) if q else t for t, q in _bashx.pattern(self.sh, right, self.io)])
            try:
                m = re.search(rx, left, re.I if "nocasematch" in self.sh.shopts else 0)
            except Exception:
                raise Failed("invalid regular expression", 2)
            self.sh.vars["BASH_REMATCH"] = [m.group(0)] + [g or "" for g in m.groups()] if m else []
            return m is not None
        if op in _TWO:
            self.i += 2
            return _binary(self.sh, left, op, _bashx.text(self.sh, self.t[self.i - 1], self.io), True)
        return left != ""
# ---- The commands
def b_true(sh, argv, io):
    return 0
def b_false(sh, argv, io):
    return 1
def b_test(sh, argv, io):
    args = argv[1:]
    if argv[0] == "[":
        if not args or args[-1] != "]":
            io.err("-bash: [: missing `]'\n")
            return 2
        args = args[:-1]
    try:
        return 0 if Test(sh, args).value() else 1
    except Failed as e:
        io.err("-bash: %s: %s\n" % (argv[0], e.text.replace("test: ", "")))
        return 2
def b_echo(sh, argv, io):
    args, newline, escapes = argv[1:], True, False
    while args and re.fullmatch(r"-[neE]+", args[0]):
        for c in args[0][1:]:
            if c == "n":
                newline = False
            else:
                escapes = c == "e"
        args = args[1:]
    s = " ".join(args)
    if escapes:
        s, cut = unescape(s)
        if cut:
            newline = False
    return 0, s + ("\n" if newline else "")
def _format(sh, form, args):  # printf: the format is used again as long as words are left
    out, used, n = "", 0, len(args)
    while True:
        i, took = 0, False
        while i < len(form):
            c = form[i]
            if c == "\\":
                k = i
                while form[k:k + 1] == "\\":  # (all that follow one another: bytes written one by one find together to one sign)
                    j = k + 1
                    k = j + 1
                    if form[j:j + 1] == "x":
                        while k < len(form) and k < j + 3 and form[k] in "0123456789abcdefABCDEF":
                            k += 1
                    elif form[j:j + 1].isdigit():
                        while k < len(form) and k < j + 3 and form[k] in "01234567":
                            k += 1
                    elif form[j:j + 1] == "c":
                        break
                s, cut = unescape(form[i:k])
                out += s
                if cut:
                    return out
                i = k
                continue
            if c != "%":
                out += c
                i += 1
                continue
            m = re.match(r"%([-+ 0#]*)(\*|\d+)?(?:\.(\*|\d+))?(\([^)]*\)T|[diouxXeEfFgGcsbq%])", form[i:])
            if not m:
                out += c
                i += 1
                continue
            i += len(m.group(0))
            flags, wide, exact, kind = m.group(1), m.group(2), m.group(3), m.group(4)
            if kind == "%":
                out += "%"
                continue
            if wide == "*":
                wide, used, took = (args[used] if used < n else "0"), used + 1, True
            if exact == "*":
                exact, used, took = (args[used] if used < n else "0"), used + 1, True
            arg = args[used] if used < n else None
            used, took = used + 1, True
            spec = "%" + flags + (wide or "") + ("." + exact if exact is not None else "")
            if kind[0] == "(":  # %(%H:%M)T: the moment that is so many seconds after 1970; -1 or nothing: now; -2: when the shell began
                if arg not in (None, "") and not arg.lstrip("-").isdigit():
                    raise Failed("printf: %s: invalid number" % arg)
                v = int(arg) if arg not in (None, "") else -1
                v = int(time.time()) if v == -1 else int(sh.began) if v == -2 else v
                out += (spec + "s") % time.strftime((kind[1:-2] or "%X").replace("%s", str(v)), time.localtime(v))
            elif kind in "diouxX":
                try:
                    v = 0 if arg in (None, "") else (ord(arg[1]) if arg[:1] in ("'", '"') and len(arg) > 1 else _bashx.number(arg, arg))
                except Failed:
                    raise Failed("printf: %s: invalid number" % arg)
                out += (spec + ("d" if kind in "diu" else kind)) % v
            elif kind in "eEfFgG":
                try:
                    v = float(arg) if arg not in (None, "") else 0.0
                except ValueError:
                    raise Failed("printf: %s: invalid number" % arg)
                out += (spec + kind) % v
            elif kind == "c":
                out += (arg or "")[:1]
            elif kind == "b":
                s, cut = unescape(arg or "")
                out += (spec + "s") % s
                if cut:
                    return out
            elif kind == "q":
                out += _escaped(arg or "")
            else:
                out += (spec + "s") % (arg or "")
        if used >= n or not took:
            return out
)py" R"py(def _escaped(s):  # printf %q: so that the shell reads it as the same word again: a\ b, $'a\nb', ''
    if s == "":
        return "''"
    if [c for c in s if ord(c) < 32 or ord(c) == 127]:
        names = {"\n": "\\n", "\t": "\\t", "\r": "\\r", "\x1b": "\\E", "'": "\\'", "\\": "\\\\"}
        return "$'" + "".join([names.get(c, "\\%03o" % ord(c) if ord(c) < 32 or ord(c) == 127 else c) for c in s]) + "'"
    return "".join([c if c.isalnum() or c in "_@%+=:,./-" or ord(c) > 127 else "\\" + c for c in s])
def b_printf(sh, argv, io):
    args, into = argv[1:], None
    if len(args) >= 2 and args[0] == "-v":
        into, args = args[1], args[2:]
    if args and args[0] == "--":
        args = args[1:]
    if not args:
        io.err("-bash: printf: usage: printf [-v var] format [arguments]\n")
        return 2
    if re.search(r"\\x(?![0-9a-fA-F])", args[0].replace("\\\\", "")):
        io.err("-bash: printf: missing hex digit for \\x\n")  # (and it goes on, as bash does)
    try:
        s = _format(sh, args[0], args[1:])
    except Failed as e:
        io.err("-bash: " + e.text + "\n")
        return 1
    if into is not None:
        sh.set(into, s)
        return 0
    return 0, s
def b_cd(sh, argv, io):
    args = [a for a in argv[1:] if a not in ("-P", "-L", "--")]
    if len(args) > 1:
        io.err("-bash: cd: too many arguments\n")
        return 1
    to = args[0] if args else (sh.var("HOME") or "/home/pi")
    said = False
    if to == "-":
        to, said = sh.var("OLDPWD"), True
        if to is None:
            io.err("-bash: cd: OLDPWD not set\n")
            return 1
    path = sh.path(to)
    if not os.path.exists(path):
        io.err("-bash: cd: %s: No such file or directory\n" % to)
        return 1
    if not os.path.isdir(path):
        io.err("-bash: cd: %s: Not a directory\n" % to)
        return 1
    if path == "/root" and not sh.root:
        io.err("-bash: cd: %s: Permission denied\n" % to)
        return 1
    sh.vars["OLDPWD"], sh.cwd = sh.cwd, path
    sh.vars["PWD"] = path
    return (0, path + "\n") if said else 0
def b_pwd(sh, argv, io):
    return 0, sh.cwd + "\n"
def _names(sh, argv, io, what):  # NAME or NAME=value, one after the other
    out = []
    for a in argv:
        k = a.find("=")
        name, value = (a, None) if k < 0 else (a[:k], a[k + 1:])
        adds = name.endswith("+")
        if adds:
            name = name[:-1]
        if not is_name(name):
            io.err("-bash: %s: `%s': not a valid identifier\n" % (what, a))
            return None
        if value is not None and value.startswith("\x01") and value[1:].isdigit():  # NAME=( ... ): the values that the shell has kept for this command
            value = _bashx.STASH.pop(int(value[1:]), [])
        out.append((name, value, adds))
    return out
def b_export(sh, argv, io):
    args = argv[1:]
    off = bool(args) and args[0] == "-n"
    if args and args[0] in ("-n", "-p", "--"):
        args = args[1:]
    if not args:
        return 0, "".join(["declare -x %s=\"%s\"\n" % (k, sh.vars[k]) for k in sorted(sh.exported) if isinstance(sh.vars.get(k), str)])
    names = _names(sh, args, io, "export")
    if names is None:
        return 1
    try:
        for name, value, adds in names:
            if value is not None:
                sh.set(name, (sh.vars.get(name) or "") + value if adds and isinstance(value, str) else value)
            if off:
                sh.exported.discard(name)
                _linux.env(name, None)
            else:
                sh.exported.add(name)
                if isinstance(sh.vars.get(name), str):
                    _linux.env(name, sh.vars[name])
    except Failed as e:
        io.err("-bash: " + e.text + "\n")
        return 1
    return 0
def _show(sh, name):
    v = sh.vars.get(name)
    flags = ("a" if isinstance(v, list) else "") + ("i" if name in sh.whole() else "") + ("r" if name in sh.fixed else "") + ("x" if name in sh.exported else "")
    if isinstance(v, list):
        return "declare -%s %s=(%s)\n" % (flags, name, " ".join(["[%d]=\"%s\"" % (k, x) for k, x in enumerate(v) if x is not None]))
    return "declare -%s %s=\"%s\"\n" % (flags or "-", name, v)
def b_declare(sh, argv, io):
    args, flags, what = argv[1:], "", argv[0]
    while args and len(args[0]) > 1 and args[0][0] in "-+" and not args[0][1:].isdigit():
        if args[0] == "--":
            args = args[1:]
            break
        flags += args[0][1:] if args[0][0] == "-" else ""
        args = args[1:]
    if "f" in flags or "F" in flags:
        out = ""
        for name in (args or sorted(sh.funcs)):
            if name not in sh.funcs:
                return 1, out
            out += ("declare -f %s\n" % name) if "F" in flags else sh.funcs[name][1] + "\n"
        return 0, out
    if what == "local" and not sh.scopes:
        io.err("-bash: local: can only be used in a function\n")
        return 1
    if "A" in flags:
        io.err("-bash: %s: (the lab's shell has arrays that are counted, not arrays with names for their places)\n" % what)
        return 1
    if not args:
        if what == "local":
            return 0
        return 0, "".join([_show(sh, k) for k in sorted(sh.vars) if not k.startswith(" ") and (not flags or ("x" in flags and k in sh.exported) or ("r" in flags and k in sh.fixed))])
    if "p" in flags:
        out, status = "", 0
        for name in args:
            if name in sh.vars:
                out += _show(sh, name)
            else:
                io.err("-bash: %s: %s: not found\n" % (what, name))
                status = 1
        return status, out
    names = _names(sh, args, io, what)
    if names is None:
        return 1
    try:
        for name, value, adds in names:
            if what == "local" and name not in sh.scopes[-1]:
                sh.scopes[-1][name] = sh.vars.get(name)
                if value is None:
                    sh.vars.pop(name, None)
            if "i" in flags:
                sh.vars[" whole"] = tuple(sh.whole()) + (name,)
            if value is not None:
                if isinstance(value, list):  # NAME=( ... )
                    old = sh.vars.get(name)
                    value = ((old if isinstance(old, list) else ([] if old is None else [old])) if adds else []) + value
                elif value.startswith("(") and value.endswith(")") and ("a" in flags or what != "readonly"):
                    value = [_bashx.text(sh, w, io) for w in _words(value[1:-1])]
                elif "i" in flags or name in sh.whole():
                    value = str(_bashx.Sum(sh, value).value())
                if adds:
                    old = sh.vars.get(name)
                    value = (old or "") + value if isinstance(value, str) and not isinstance(old, list) else value
                sh.set(name, value)
            elif "a" in flags and name not in sh.vars:
                sh.vars[name] = []
            if "x" in flags:
                sh.exported.add(name)
                if isinstance(sh.vars.get(name), str):
                    _linux.env(name, sh.vars[name])
            if "r" in flags or what == "readonly":
                sh.fixed.add(name)
    except Failed as e:
        io.err("-bash: " + (what + ": " if what in ("declare", "typeset", "local") and e.text.endswith(": readonly variable") else "") + e.text + "\n")
        return 1
    return 0
def _words(text):  # the words of a text, as the parser cuts them
    toks = _bashp.Lexer(text).run()
    return [t[1] for t in toks if t[0] == "w"]
def b_unset(sh, argv, io):
    args, funcs = argv[1:], False
    while args and args[0] in ("-v", "-f"):
        funcs, args = args[0] == "-f", args[1:]
    status = 0
    for a in args:
        try:
            m = re.fullmatch(r"(\w+)\[(.+)\]", a)
            if funcs:
                sh.funcs.pop(a, None)
            elif m and isinstance(sh.vars.get(m.group(1)), list):
                k, v = _bashx.place(sh, m.group(2)), sh.vars[m.group(1)]
                if -len(v) <= k < len(v):  # (its place stays, without a value: the others keep theirs)
                    v[k] = None
                    while v and v[-1] is None:
                        v.pop()
            elif a in sh.vars:
                sh.unset(a)
                _linux.env(a, None)
            else:
                sh.funcs.pop(a, None)
        except Failed as e:
            io.err("-bash: " + e.text + "\n")
            status = 1
    return status
def b_set(sh, argv, io):
    args = argv[1:]
    if not args:
        out = ""
        for k in sorted(sh.vars):
            v = sh.vars[k]
            if not k.startswith(" "):
                out += "%s=(%s)\n" % (k, " ".join(["[%d]=\"%s\"" % (n, x) for n, x in enumerate(v) if x is not None])) if isinstance(v, list) else "%s=%s\n" % (k, quote(v))
        return 0, out
    while args:
        a = args[0]
        if a == "--":
            sh.params = args[1:]
            return 0
        if len(a) > 1 and a[0] in "-+" and not a[1:].isdigit():
            for c in a[1:]:
                if c == "o":
                    if len(args) < 2:
                        return 0, _bashc.listed(sh, a[0] == "+")
                    k = _bashc.key(args[1])
                    if k is None:
                        io.err("-bash: set: %s: invalid option name\n" % args[1])
                        return 2
                    _bashc.switch(sh, k, a[0] == "-")
                    args = args[1:]
                elif c not in _bashc.LETTERS:
                    io.err("-bash: set: %s%s: invalid option\nset: usage: set [-abefhkmnptuvxBCEHPT] [-o option-name] [--] [-] [arg ...]\n" % (a[0], c))
                    return 2
                else:
                    _bashc.switch(sh, c, a[0] == "-")
            args = args[1:]
        else:
            sh.params = args
            return 0
    return 0
)py" R"py(def b_shift(sh, argv, io):
    try:
        n = int(argv[1]) if len(argv) > 1 else 1
    except ValueError:
        io.err("-bash: shift: %s: numeric argument required\n" % argv[1])
        return 1
    if n < 0 or n > len(sh.params):
        return 1
    sh.params = sh.params[n:]
    return 0
def _count(sh, argv, io, otherwise):
    if len(argv) < 2:
        return otherwise
    try:
        return int(argv[1])
    except ValueError:
        io.err("-bash: %s: %s: numeric argument required\n" % (argv[0], argv[1]))
        return None
def b_return(sh, argv, io):
    n = _count(sh, argv, io, sh.status)
    raise Return(2 if n is None else n & 255)
def b_exit(sh, argv, io):
    if sh.keys and sh.deep == 0:
        sys.stdout.write("logout\n" if sh.name == "-bash" else "exit\n")
        if sh.halts(io):
            return 1
    n = _count(sh, argv, io, sh.status)
    raise Exit(2 if n is None else n & 255)
def b_break(sh, argv, io):
    n = _count(sh, argv, io, 1)
    if sh.loops == 0:
        io.err("-bash: %s: only meaningful in a `for', `while', or `until' loop\n" % argv[0])
        return 0
    raise Break(max(1, n or 1), argv[0] == "continue")
def b_read(sh, argv, io):
    args, raw, prompt, array, count, quiet, limit, unit, stop, exact = argv[1:], False, None, None, None, False, None, None, None, False
    while args and args[0].startswith("-") and len(args[0]) > 1:
        a, args = args[0], args[1:]
        if a == "--":
            break
        for k, c in enumerate(a[1:]):
            if c == "r":
                raw = True
            elif c == "s":
                quiet = True
            elif c in "ptanNdu":
                rest = a[k + 2:]
                if rest == "" and args:
                    rest, args = args[0], args[1:]
                if c == "p":
                    prompt = rest
                elif c == "a":
                    array = rest
                elif c in "nN":
                    count, exact = (int(rest) if rest.isdigit() else None), c == "N"
                elif c == "d":
                    stop = rest[:1] or "\0"
                elif c == "t":
                    try:
                        limit = float(rest)
                    except ValueError:
                        limit = None
                elif c == "u":
                    unit = rest
                break
    if unit is not None and unit != "0":  # read -u 3: from what the shell has opened under this number
        got = sh.fds.get(int(unit)) if unit.isdigit() else None
        if got is None or got[0] != "r":
            io.err("-bash: read: %s: invalid file descriptor: Bad file descriptor\n" % unit)
            return 1
        io = IO(got[1], io.out, io.err, io.errfd, io.joined)
    if prompt is not None and isinstance(io.inp, Terminal):
        sys.stdout.write(prompt)
    if limit is not None and isinstance(io.inp, Terminal):  # read -t 5: so long it waits for a line, and no longer
        if limit <= 0:
            return 0 if _core.waiting() > 0 else 1
        end = time.time() + limit
        while _core.waiting() == 0 and time.time() < end:
            time.sleep(min(0.05, max(0.001, end - time.time())))
        if _core.waiting() == 0:
            for name in args or ["REPLY"]:
                sh.vars[name] = ""
            return 142
    text, ended, exact = "", False, exact and count is not None
    while True:  # one line; with -d up to that sign, with -N so many signs, whatever lines that takes
        line = io.inp.readline(False) if quiet and isinstance(io.inp, Terminal) else io.inp.readline()
        if line == "":
            break
        k = line.find("\n" if stop is None and not exact else stop) if stop is not None or not exact else -1
        if k >= 0:
            text, ended = text + line[:k], True
            io.inp.unread(line[k + 1:])
            break
        text += line
        if exact and len(text) >= count:
            break
    if text == "" and not ended:
        for name in args or ["REPLY"]:
            sh.vars[name] = ""
        return 1
    if count is not None and len(text) > count:  # -n, -N: so many signs at most; the others stay to be read
        io.inp.unread(text[count:] + ("\n" if ended and stop is None else stop if ended else ""))
        text, ended = text[:count], True
    ended = ended or (exact and len(text) >= count)
    if not raw:
        while text.endswith("\\") and not text.endswith("\\\\"):
            more = io.inp.readline()
            text = text[:-1] + (more[:-1] if more.endswith("\n") else more)
            if more == "":
                break
        text = re.sub(r"\\(.)", r"\1", text)
    ifs = sh.var("IFS")
    ifs = " \t\n" if ifs is None or isinstance(ifs, list) else ifs
    blank = "".join([c for c in ifs if c in " \t\n"])
    try:
        if array is not None:
            sh.set(array, text.split() if not [c for c in ifs if c not in " \t\n"] else [x.strip(blank) for x in re.split("[" + re.escape(ifs) + "]", text)])
            return 0 if ended else 1
        if not args:
            sh.set("REPLY", text)
            return 0 if ended else 1
        text = text.strip(blank) if blank else text
        hard = "".join([c for c in ifs if c not in " \t\n"])
        for k, name in enumerate(args):
            if k == len(args) - 1:
                sh.set(name, text.rstrip(blank) if blank else text)
                break
            if ifs == "":
                piece, text = text, ""
            else:
                m = re.search("[" + re.escape(blank) + "]*[" + re.escape(hard) + "][" + re.escape(blank) + "]*|[" + re.escape(blank) + "]+" if hard and blank else "[" + re.escape(ifs) + "]" + ("+" if not hard else ""), text)
                piece, text = (text, "") if not m else (text[:m.start()], text[m.end():])
            sh.set(name, piece)
    except Failed as e:
        io.err("-bash: " + e.text + "\n")
        return 1
    return 0 if ended else 1  # (what comes in ended before its line did: the text is taken, and the command fails)
def b_source(sh, argv, io):
    if len(argv) < 2:
        io.err("-bash: %s: filename argument required\n" % argv[0])
        return 2
    path = sh.path(argv[1])
    try:
        text = sh.slurp(path)
    except (OSError, UnicodeDecodeError) as e:
        io.err("-bash: %s: %s\n" % (argv[1], why(e)))
        return 1
    return sh.script(text, argv[1:], io, True)
def b_eval(sh, argv, io):
    text = " ".join(argv[1:])
    if text.strip() == "":
        return 0
    return sh.lines(text, io, max(1, sh.line), True, "eval")  # (bash counts all of it as the line that eval stands in)
def b_exec(sh, argv, io):
    args = [a for a in argv[1:] if a not in ("-a", "-l", "-c")]
    if not args:
        return 0
    status = yield from sh.call(args, io)
    raise Exit(status)
def b_alias(sh, argv, io):
    args = [a for a in argv[1:] if a != "-p"]
    def shown(k):
        return "alias %s='%s'\n" % (k, sh.aliases[k].replace("'", "'\\''"))
    if not args:
        return 0, "".join([shown(k) for k in sorted(sh.aliases)])
    out, status = "", 0
    for a in args:
        k = a.find("=")
        if k > 0:
            sh.aliases[a[:k]] = a[k + 1:]
        elif a in sh.aliases:
            out += shown(a)
        else:
            io.err("-bash: alias: %s: not found\n" % a)
            status = 1
    return status, out
def b_unalias(sh, argv, io):
    status = 0
    for a in argv[1:]:
        if a == "-a":
            sh.aliases.clear()
        elif a in sh.aliases:
            del sh.aliases[a]
        else:
            io.err("-bash: unalias: %s: not found\n" % a)
            status = 1
    return status
def where(sh, name):  # the file that a command is, as 'which' names it; None: there is none
    if name in _bashb_places:
        return _bashb_places[name]
    if name in TOOLS:
        return ("/usr/sbin/" if name in _SBIN else "/usr/bin/") + name
    if name in TABLE and name in ("echo", "printf", "test", "[", "true", "false", "pwd", "kill", "sleep", "time", "sudo", "bash", "sh", "nohup", "timeout", "which", "env"):
        return "/usr/bin/" + name
    for d in (sh.var("PATH") or "").split(":"):
        if d and os.path.isfile(d.rstrip("/") + "/" + name):
            return d.rstrip("/") + "/" + name
    return None
_bashb_places = {"python3": "/usr/bin/python3", "python": "/usr/bin/python", "python3.13": "/usr/bin/python3.13"}
_SBIN = ("shutdown", "reboot", "halt", "poweroff", "ifconfig", "arp", "iwconfig", "iwlist", "iwgetid", "modprobe", "lsmod", "insmod", "rmmod", "depmod", "i2cdetect", "i2cget", "i2cset", "i2cdump",
         "service", "rfkill", "adduser", "useradd", "usermod", "visudo", "ldconfig", "partprobe", "swapon", "swapoff")  # those that Raspberry Pi OS keeps in /usr/sbin
_PURE = ("cd", "export", "unset", "set", "shift", "local", "declare", "typeset", "readonly", "return", "exit", "logout", "break", "continue", "read", "source", ".", "eval", "exec", "alias", "unalias",
         "type", "command", "builtin", "history", "jobs", "fg", "bg", "wait", "trap", "let", "getopts", "umask", "ulimit", "times", "help", ":", "true", "false", "echo", "printf", "test", "[", "pwd", "kill",
         "hash", "shopt", "disown", "complete", "bind", "mapfile", "readarray", "pushd", "popd", "dirs")
)py" R"py(def b_which(sh, argv, io):
    out, status = "", 0
    for a in [a for a in argv[1:] if not a.startswith("-")]:
        p = where(sh, a)
        if p is None:
            status = 1
        else:
            out += p + "\n"
    return status, out
def b_history(sh, argv, io):
    if len(argv) > 1 and argv[1] == "-c":
        del sh.history[:]
        return 0
    n = int(argv[1]) if len(argv) > 1 and argv[1].isdigit() else len(sh.history)
    first = max(0, len(sh.history) - n)
    return 0, "".join(["%5d  %s\n" % (k + 1, sh.history[k]) for k in range(first, len(sh.history))])
def b_let(sh, argv, io):
    v = 0
    try:
        for a in argv[1:]:
            v = _bashx.Sum(sh, a).value()
    except Failed as e:
        io.err("-bash: " + ("" if e.text.endswith(": readonly variable") else "let: ") + e.text + "\n")
        return 1
    return 0 if v != 0 else 1
def b_getopts(sh, argv, io):
    if len(argv) < 3:
        io.err("-bash: getopts: usage: getopts optstring name [arg ...]\n")
        return 2
    spec, name, args = argv[1], argv[2], argv[3:] if len(argv) > 3 else sh.params
    quiet = spec.startswith(":")
    spec = spec.lstrip(":")
    try:
        at = int(sh.var("OPTIND") or "1")
    except ValueError:
        at = 1
    inside = int(sh.vars.get(" optpos", "1"))
    if at > len(args) or not args[at - 1].startswith("-") or args[at - 1] == "-":
        sh.vars[name] = "?"
        return 1
    if args[at - 1] == "--":
        sh.vars["OPTIND"], sh.vars[name] = str(at + 1), "?"
        return 1
    word = args[at - 1]
    c = word[inside]
    last = inside + 1 >= len(word)
    sh.vars.pop("OPTARG", None)
    k = spec.find(c)
    if k < 0 or c == ":":
        sh.vars[name] = "?"
        if quiet:
            sh.vars["OPTARG"] = c
        else:
            io.err("%s: illegal option -- %s\n" % (sh.name, c))
    elif spec[k + 1:k + 2] == ":":
        if not last:
            sh.vars["OPTARG"], last = word[inside + 1:], True
        elif at < len(args):
            sh.vars["OPTARG"] = args[at]
            at += 1
        else:
            sh.vars[name] = ":" if quiet else "?"
            if quiet:
                sh.vars["OPTARG"] = c
            else:
                io.err("%s: option requires an argument -- %s\n" % (sh.name, c))
            sh.vars["OPTIND"], sh.vars[" optpos"] = str(at + 1), "1"
            return 0
        sh.vars[name] = c
    else:
        sh.vars[name] = c
    if last:
        sh.vars["OPTIND"], sh.vars[" optpos"] = str(at + 1), "1"
    else:
        sh.vars["OPTIND"], sh.vars[" optpos"] = str(at), str(inside + 1)
    return 0
def b_quiet(sh, argv, io):  # things that a real shell has and that change nothing here
    return 0
_LIMITS = (("R", "real-time non-blocking time  (microseconds, -R)", "unlimited"), ("c", "core file size              (blocks, -c)", "0"),
           ("d", "data seg size               (kbytes, -d)", "unlimited"), ("e", "scheduling priority                 (-e)", "0"),
           ("f", "file size                   (blocks, -f)", "unlimited"), ("i", "pending signals                     (-i)", "14813"),
           ("l", "max locked memory           (kbytes, -l)", "485632"), ("m", "max memory size             (kbytes, -m)", "unlimited"),
           ("n", "open files                          (-n)", "1024"), ("p", "pipe size                (512 bytes, -p)", "8"),
           ("q", "POSIX message queues         (bytes, -q)", "819200"), ("r", "real-time priority                  (-r)", "0"),
           ("s", "stack size                  (kbytes, -s)", "8192"), ("t", "cpu time                   (seconds, -t)", "unlimited"),
           ("u", "max user processes                  (-u)", "14813"), ("v", "virtual memory              (kbytes, -v)", "unlimited"),
           ("x", "file locks                          (-x)", "unlimited"))
_LIMIT = {}  # those that were set here (nothing in the lab runs into one)
def b_ulimit(sh, argv, io):
    args = [a for a in argv[1:] if a not in ("-S", "-H")]
    if "-a" in args:
        return 0, "".join(["%s %s\n" % (label, _LIMIT.get(k, v)) for k, label, v in _LIMITS])
    key = args[0][1:] if args and args[0].startswith("-") else "f"
    rest = args[1:] if args and args[0].startswith("-") else args
    known = [x for x in _LIMITS if x[0] == key]
    if not known:
        io.err("-bash: ulimit: %s: invalid option\nulimit: usage: ulimit [-SHabcdefiklmnpqrstuvxPRT] [limit]\n" % args[0])
        return 2
    if rest:
        if not (rest[0].isdigit() or rest[0] in ("unlimited", "hard", "soft")):
            io.err("-bash: ulimit: %s: invalid number\n" % rest[0])
            return 1
        if rest[0] not in ("hard", "soft"):
            _LIMIT[key] = rest[0]
        return 0
    return 0, _LIMIT.get(key, known[0][2]) + "\n"
def b_times(sh, argv, io):
    return 0, "0m0.010s 0m0.010s\n0m0.000s 0m0.000s\n"
def b_sleep(sh, argv, io):
    total = 0.0
    for a in argv[1:]:
        m = re.fullmatch(r"(\d+\.?\d*|\.\d+)([smhd]?)", a)
        if not m:
            io.err("sleep: invalid time interval \u2018%s\u2019\nTry 'sleep --help' for more information.\n" % a)
            return 1
        total += float(m.group(1)) * {"": 1, "s": 1, "m": 60, "h": 3600, "d": 86400}[m.group(2)]
    if len(argv) < 2:
        io.err("sleep: missing operand\nTry 'sleep --help' for more information.\n")
        return 1
    time.sleep(total)
    return 0
def b_time(sh, argv, io):
    t0 = _linux.now()
    status = 0
    if len(argv) > 1:
        status = yield from sh.call(argv[1:], io)
    d = _linux.now() - t0
    io.err("\nreal\t%dm%.3fs\nuser\t0m%.3fs\nsys\t0m%.3fs\n" % (int(d // 60), d % 60, min(d, 0.004 + d * 0.02), min(d, 0.004)))
    return status
def b_sudo(sh, argv, io):
    args, shell, login, user = argv[1:], False, False, "root"
    while args and args[0].startswith("-"):
        a, args = args[0], args[1:]
        if a in ("-u", "--user") and args:
            user, args = args[0], args[1:]
        elif a.startswith("-u") and len(a) > 2 and a[2] != "-":
            user = a[2:]
        elif a in ("-g", "-C", "-p") and args:
            args = args[1:]
        elif a in ("-i", "-s", "--login", "--shell"):
            shell, login = True, login or a in ("-i", "--login")
        elif a in ("-v", "-k", "-K", "-n", "-E", "-H", "--"):
            pass
        elif a in ("-l", "--list"):
            return 0, "User pi may run the following commands on raspberrypi:\n    (ALL : ALL) ALL\n    (ALL) NOPASSWD: ALL\n"
    user = {"#0": "root", "#1000": "pi"}.get(user, user)
    if user not in ("root", "pi"):
        try:
            known = user in [line.split(":")[0] for line in sh.slurp("/etc/passwd").split("\n")]
        except (OSError, UnicodeDecodeError):
            known = False
        if known:
            io.err("sudo: (the lab's Raspberry Pi runs programs as pi or as root, and as nobody else)\n")
        else:
            io.err("sudo: unknown user %s\nsudo: error initializing audit plugin sudoers_audit\n" % user)
        return 1
    sub, home = sh.fork(), "/root" if user == "root" else "/home/pi"
    sub.root, sub.deep = user == "root", sh.deep
    sub.vars["USER"] = sub.vars["LOGNAME"] = user
    sub.vars["SUDO_USER"], sub.vars["HOME"] = "root" if sh.root else "pi", home
    if (shell and not args) or (args and args[0] in ("su", "bash", "sh") and len(args) == 1) or (args[:2] == ["su", "-"] and len(args) == 2):
        sub.cwd = home if login or args[1:] == ["-"] else sub.cwd
        return rooted(_shell(sub, io), sub.root)
    if not args:
        io.err("usage: sudo -h | -K | -k | -V\nusage: sudo [-ABbEHnPS] [-u user] [VAR=value] [-i | -s] [command [arg ...]]\n")
        return 1
    if login:  # sudo -i command: it is carried out by that user's shell, at home
        sub.cwd = home
    return rooted(sub.call(args, io), sub.root)
def _shell(sub, io):  # a shell within the shell: exit leads back
    sub.keys, sub.jobs, sub.name, sub.deep = True, [], "bash", 0
    io = IO(io.inp, io.out, sub.through(io.err), io.errfd, io.joined)  # (what it says of mistakes begins with its own name)
    try:
        status = sub.interact(io)
    except Exit as e:
        status = e.status
    if False:
        yield ""
    return status
def b_bash(sh, argv, io):
    args, trace = argv[1:], False
    while args and args[0] in ("-x", "-e", "-l", "--login", "-i", "--"):
        trace, args = trace or args[0] == "-x", args[1:]
    if not args:
        if not isinstance(io.inp, Terminal):
            return sh.script(io.inp.read(), [argv[0]], io)
        return _shell(sh.fork(), io)
    if args[0] == "-c":
        if len(args) < 2:
            io.err("%s: -c: option requires an argument\n" % argv[0])
            return 2
        return sh.script(args[1], [args[2] if len(args) > 2 else argv[0]] + args[3:], io, False, "-c")
    path = sh.path(args[0])
    try:
        text = sh.slurp(path)
    except (OSError, UnicodeDecodeError) as e:
        io.err("%s: %s: %s\n" % (argv[0], args[0], why(e)))
        return 127
    return sh.script(("set -x\n" if trace else "") + text, args, io)
)py" R"py(def b_nohup(sh, argv, io):  # the command goes on when its terminal has gone; as GNU's, it says what it does with the ends that lead to the terminal
    if len(argv) < 2:
        io.err("nohup: missing operand\nTry 'nohup --help' for more information.\n")
        return 125
    keys, screen, errs = isinstance(io.inp, Terminal), io.out == 0, io.errfd == 0
    line = " ".join([quote(a) for a in argv[1:]])
    lies = where(sh, argv[1]) if "/" not in argv[1] else argv[1] if os.path.isfile(argv[1]) else None  # (it runs a file, not a word of the shell's own)
    if screen:
        io.err("nohup: %sappending output to 'nohup.out'\n" % ("ignoring input and " if keys else ""))
        line += " >> nohup.out" + (" 2>&1" if errs else "")
    elif errs:
        io.err("nohup: %sredirecting stderr to stdout\n" % ("ignoring input and " if keys else ""))
        line += " 2>&1"
    elif keys:
        io.err("nohup: ignoring input\n")
    if lies is None:
        io.err(missing(argv[1]) if argv[1] in _REAL else "nohup: failed to run command '%s': No such file or directory\n" % argv[1])
        return 127
    return sh.lines(line + (" < /dev/null" if keys else ""), io, max(1, sh.line), True, "nohup")
def b_builtin(sh, argv, io):
    if len(argv) < 2:
        return 0
    fn = TABLE.get(argv[1])
    if fn is None or argv[1] not in _PURE:
        io.err("-bash: builtin: %s: not a shell builtin\n" % argv[1])
        return 1
    return fn(sh, argv[1:], io)
def b_help(sh, argv, io):
    names = sorted(set(list(TABLE) + list(TOOLS)))
    out = "GNU bash, version %s (aarch64-unknown-linux-gnu)\n(This is the lab's own small shell. What it knows, besides the language of the shell itself:)\n" % (sh.var("BASH_VERSION") or "")
    line = ""
    for n in names:
        if len(line) + len(n) + 1 > 78:
            out, line = out + line.rstrip() + "\n", ""
        line += n + " "
    return 0, out + line.rstrip() + "\n"
def missing(name):
    if name in _REAL:  # (to say that there is no such command would not be true of a real one)
        return "-bash: %s: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)\n" % name
    return "-bash: %s: command not found\n" % name
_REAL = set(("tar gzip gunzip zcat bzip2 bunzip2 xz unxz unzip dd openssl gpg perl gcc g++ cc make strings split join csplit pr fmt numfmt locale localectl loginctl hostnamectl "
             "fdisk parted mkfs fsck blkid chroot mknod nice renice wall write mesg script last lastlog dc look traceroute tracepath route wpa_cli wpa_passphrase bluetoothctl "
             "hciconfig aplay arecord amixer alsamixer speaker-test raspinfo evtest i2ctransfer stdbuf unexpand tsort sum cksum b2sum sha512sum sha224sum sha384sum shred link unlink "
             "install mkfifo pathchk pinky users logname nologin chpasswd groupadd groupdel userdel deluser addgroup delgroup gpasswd newgrp sg runuser setsid flock ionice taskset "
             "chrt lsns nsenter unshare prlimit ulimit vmstat slabtop pmap pwdx skill snice tload sysctl zless zmore zgrep zdiff bzcat xzcat lzma cpio ar nm objdump readelf ldd "
             "python3-config pydoc3 pygettext3 lsattr chattr getfacl setfacl e2fsck resize2fs tune2fs dumpe2fs mkswap losetup umount findmnt lsof fuser killall5 pstree peekfd "
             "dpkg-query dpkg-deb apt-key apt-mark apt-config update-alternatives debconf systemd-analyze systemd-run busctl coredumpctl networkctl resolvectl timedatectl "
             "ifup ifdown dhcpcd iw wpa_supplicant hostapd nft iptables ip6tables ntpq bc lspci whereis usermod useradd adduser visudo").split()) - set(("bc", "timedatectl", "ulimit"))
def pack(sh, line=1):  # what a shell that runs beside this one has to know, as one text; line: where in the script its commands begin
    return json.dumps({"vars": dict([(k, v) for k, v in sh.vars.items() if not isinstance(v, tuple)]), "funcs": dict([(k, v[1]) for k, v in sh.funcs.items()]), "params": sh.params,
                       "opts": sorted(sh.opts), "name": sh.name, "aliases": sh.aliases, "root": sh.root, "scripted": sh.scripted, "line": line, "shopts": sorted(sh.shopts),
                       "level": sh.level + 1, "sources": sh.sources, "whole": list(sh.whole())})
def begin(sh, state):
    sh.cwd = os.getcwd()
    for k, v in (("HOME", "/home/pi"), ("USER", "pi"), ("LOGNAME", "pi"), ("SHELL", "/bin/bash"), ("LANG", "en_GB.UTF-8"), ("TERM", "linux"),
                 ("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/usr/local/games:/usr/games"), ("XDG_RUNTIME_DIR", "/run/user/1000")):
        if k not in sh.vars:
            sh.vars[k] = v
            sh.exported.add(k)
            _linux.env(k, v)
    for k, v in (("BASH_VERSION", "5.2.37(1)-release"), ("HOSTTYPE", "aarch64"), ("OSTYPE", "linux-gnu"), ("MACHTYPE", "aarch64-unknown-linux-gnu"), ("UID", "1000"), ("EUID", "1000"), ("PS2", "> "),
                 ("PPID", str(_linux.me()[1])), ("OPTIND", "1"), ("BASH", "/usr/bin/bash")):
        sh.vars[k] = v
    sh.vars["BASH_VERSINFO"], sh.shopts = ["5", "2", "37", "1", "release", "aarch64-unknown-linux-gnu"], set(_bashc.SCRIPT)
    sh.mask = _bashc.MASK[0] = os.umask(0o022)  # (what the program that has started this one had)
    os.umask(sh.mask)
    if state is None:  # a shell of its own, and not a part of one: one level deeper
        sh.vars["SHLVL"] = str(int(sh.vars["SHLVL"]) + 1) if str(sh.vars.get("SHLVL", "")).isdigit() else "1"
        sh.exported.add("SHLVL")
        _linux.env("SHLVL", sh.vars["SHLVL"])
    try:
        sh.vars["HOSTNAME"] = sh.slurp("/etc/hostname").strip() or "raspberrypi"
    except (OSError, UnicodeDecodeError):
        sh.vars["HOSTNAME"] = "raspberrypi"
    if state:
        s = json.loads(state)
        for k, v in s["vars"].items():
            sh.vars[k] = v
        for k, v in s["funcs"].items():
            try:
                tree = parse(v)
                sh.funcs[k] = (tree[1][0][0][2], v)
            except (Incomplete, Wrong, IndexError):
                pass
        sh.params, sh.opts, sh.name, sh.aliases, sh.root = s["params"], set(s["opts"]), s["name"], s["aliases"], s["root"]
        sh.scripted, sh.first, sh.shopts = bool(s.get("scripted")), int(s.get("line") or 1), set(s.get("shopts") or _bashc.SCRIPT)
        sh.level, sh.sources = int(s.get("level") or 0), list(s.get("sources") or [])
        if s.get("whole"):
            sh.vars[" whole"] = tuple(s["whole"])
def welcome(sh, io):  # what a shell at the keys reads first
    home = "/root" if sh.root else "/home/pi"
    for path in ([home + "/.bash_profile"] if os.path.isfile(home + "/.bash_profile") else [home + "/.profile"]) + [home + "/.bashrc"]:
        if not os.path.isfile(path):
            continue
        try:
            for chunk in sh.script(sh.slurp(path), [path], io, True):
                sys.stdout.write(chunk)
        except (Exit, Return, Break, OSError, UnicodeDecodeError):
            pass
        except Failed as e:
            io.err("-bash: %s: %s\n" % (path, e.text))
        sh.status = 0
TABLE = {"true": b_true, "false": b_false, ":": b_true, "test": b_test, "[": b_test, "echo": b_echo, "printf": b_printf, "cd": b_cd, "pwd": b_pwd, "export": b_export,
         "declare": b_declare, "typeset": b_declare, "local": b_declare, "readonly": b_declare, "unset": b_unset, "set": b_set, "shift": b_shift, "return": b_return, "exit": b_exit,
         "logout": b_exit, "break": b_break, "continue": b_break, "read": b_read, "source": b_source, ".": b_source, "eval": b_eval, "exec": b_exec, "alias": b_alias, "unalias": b_unalias,
         "type": _bashc.b_type, "command": _bashc.b_command, "which": b_which, "history": b_history, "jobs": b_jobs, "fg": b_fg, "bg": b_fg, "wait": b_wait, "kill": b_kill, "trap": b_trap, "let": b_let,
         "getopts": b_getopts, "umask": _bashc.b_umask, "ulimit": b_ulimit, "times": b_times, "sleep": b_sleep, "time": b_time, "sudo": b_sudo, "bash": b_bash, "sh": b_bash, "nohup": b_nohup,
         "builtin": b_builtin, "help": b_help, "hash": _bashc.b_hash, "shopt": _bashc.b_shopt, "disown": b_disown, "complete": b_quiet, "bind": b_quiet,
         "mapfile": _bashc.b_mapfile, "readarray": _bashc.b_mapfile, "pushd": _bashc.b_dirs, "popd": _bashc.b_dirs, "dirs": _bashc.b_dirs}
TOOLS = {}
for _n in ("uptime", "uname", "hostname", "whoami", "id", "groups", "env", "printenv", "clear", "reset", "tty", "tput", "stty", "nproc", "arch", "getconf", "free", "ps", "top", "htop", "pgrep", "pkill",
           "killall", "pidof", "w", "who", "watch", "timeout", "lsb_release", "lscpu", "lsblk", "lsusb", "mount", "dmesg", "lsmod", "timedatectl", "cal", "ncal", "sync", "modprobe", "rmmod",
           "insmod", "ldconfig", "udevadm", "depmod", "partprobe", "swapoff", "swapon", "apt", "apt-get", "apt-cache", "dpkg", "aptitude", "snap", "rpi-update", "rpi-eeprom-update", "pip", "pip3",
           "pipx", "nano", "vi", "vim", "emacs", "pico", "ed", "mcedit", "joe", "git", "svn", "rsync", "scp", "sftp", "ftp", "ssh", "telnet", "screen", "tmux", "ssh-keygen", "man", "info",
           "apropos", "whatis", "passwd", "su", "adduser", "useradd", "usermod", "visudo", "chsh", "startx", "xrandr", "chromium", "chromium-browser", "firefox", "thonny", "geany", "lxterminal",
           "xdg-open", "pcmanfm"):
    TOOLS[_n] = "_tooly"
for _n in ("pinctrl", "raspi-gpio", "gpiodetect", "gpioinfo", "gpioget", "gpioset", "gpiomon", "i2cdetect", "i2cget", "i2cset", "i2cdump", "vcgencmd", "raspi-config", "dtoverlay", "dtparam",
           "pinout", "ir-keytable", "ir-ctl", "rpicam-still", "rpicam-jpeg", "rpicam-hello", "rpicam-vid", "rpicam-raw", "libcamera-still", "libcamera-jpeg", "libcamera-hello", "libcamera-vid", "raspistill",
           "raspivid"):
    TOOLS[_n] = "_toolp"
for _n in ("awk", "mawk", "gawk", "nawk"):
    TOOLS[_n] = "_toola"
TOOLS["sed"] = "_toole"
for _n in ("curl", "wget"):
    TOOLS[_n] = "_toolw"
for _n in ("ping", "ip", "ifconfig", "iwconfig", "iwgetid", "iwlist", "nmcli", "host", "nslookup", "getent", "rfkill", "ss", "netstat", "nc", "netcat", "arp"):
    TOOLS[_n] = "_tooln"
for _n in ("systemctl", "service", "journalctl", "logger", "crontab", "shutdown", "reboot", "poweroff", "halt", "pigpiod"):
    TOOLS[_n] = "_tools"
for _n in ("ls", "dir", "cp", "mv", "rm", "mkdir", "rmdir", "touch", "chmod", "chown", "chgrp", "stat", "find", "du", "df", "file", "realpath", "readlink", "mktemp", "diff", "cmp", "ln", "truncate"):
    TOOLS[_n] = "_toolf"
for _n in ("comm", "fold", "expand", "column", "shuf", "factor", "od", "paste", "cat", "tac", "head", "tail", "wc", "grep", "egrep", "fgrep", "sort", "uniq", "cut", "tr", "tee", "rev", "nl", "seq", "yes", "xargs", "basename", "dirname", "expr", "date", "md5sum", "sha1sum", "sha256sum", "base64", "xxd", "hexdump", "bc", "less", "more"):
    TOOLS[_n] = "_toolt"
)py", nullptr},
    {"_bashc", kPi, R"py(
import sys, os, time, re, _core, _linux
import _bashp, _bashx
from _bashp import is_name
from _bashx import Failed, IO, Text, Terminal, why, quote
# More of the commands that belong to the shell itself: what it is set to (shopt, set -o), what a word is taken for (type, command,
# hash), mapfile, the folders that it has put aside (pushd, popd, dirs), umask, and how 'time' words what it has measured.
SHOPT = ("autocd", "assoc_expand_once", "cdable_vars", "cdspell", "checkhash", "checkjobs", "checkwinsize", "cmdhist", "compat31", "compat32", "compat40", "compat41", "compat42",
         "compat43", "compat44", "complete_fullquote", "direxpand", "dirspell", "dotglob", "execfail", "expand_aliases", "extdebug", "extglob", "extquote", "failglob", "force_fignore",
         "globasciiranges", "globskipdots", "globstar", "gnu_errfmt", "histappend", "histreedit", "histverify", "hostcomplete", "huponexit", "inherit_errexit", "interactive_comments",
         "lastpipe", "lithist", "localvar_inherit", "localvar_unset", "login_shell", "mailwarn", "no_empty_cmd_completion", "nocaseglob", "nocasematch", "noexpand_translation",
         "nullglob", "patsub_replacement", "progcomp", "progcomp_alias", "promptvars", "restricted_shell", "shift_verbose", "sourcepath", "varredir_close", "xpg_echo")
SCRIPT = ("checkwinsize", "cmdhist", "complete_fullquote", "extquote", "force_fignore", "globasciiranges", "globskipdots", "hostcomplete", "interactive_comments", "patsub_replacement",
          "progcomp", "promptvars", "sourcepath")  # what is switched on in a shell that reads a script
KEYS = ("checkwinsize", "cmdhist", "complete_fullquote", "expand_aliases", "extquote", "force_fignore", "globasciiranges", "globskipdots", "histappend", "interactive_comments",
        "login_shell", "patsub_replacement", "progcomp", "promptvars", "sourcepath")  # and in one at the keys of a Raspberry Pi
SETO = (("allexport", "a"), ("braceexpand", "B"), ("emacs", ""), ("errexit", "e"), ("errtrace", "E"), ("functrace", "T"), ("hashall", "h"), ("histexpand", "H"), ("history", ""),
        ("ignoreeof", ""), ("interactive-comments", ""), ("keyword", "k"), ("monitor", "m"), ("noclobber", "C"), ("noexec", "n"), ("noglob", "f"), ("nolog", ""), ("notify", "b"),
        ("nounset", "u"), ("onecmd", "t"), ("physical", "P"), ("pipefail", ""), ("posix", ""), ("privileged", "p"), ("verbose", "v"), ("vi", ""), ("xtrace", "x"))
LETTERS = "".join([x[1] for x in SETO])
def key(name):  # how the shell notes one of set -o: by its letter, or by its name if it has none; None: there is no such one
    for n, letter in SETO:
        if n == name:
            return letter or n
    return None
def seto(sh, name):  # is this one of set -o switched on?
    k = key(name)
    if k in sh.opts:
        return True
    if "!" + k in sh.opts:
        return False
    return name in ("braceexpand", "hashall", "interactive-comments") or ((sh.keys or sh.born) and name in ("emacs", "histexpand", "history", "monitor"))
def switch(sh, k, on):  # k: as key() gives it
    if on:
        sh.opts.add(k)
        sh.opts.discard("!" + k)
    else:
        sh.opts.discard(k)
        sh.opts.add("!" + k)  # (some are on by themselves: that one is off now has to be noted)
def listed(sh, plus=False):  # set -o, and set +o: the same as commands
    if plus:
        return "".join(["set %so %s\n" % ("-" if seto(sh, n) else "+", n) for n, l in SETO])
    return "".join(["%-15s\t%s\n" % (n, "on" if seto(sh, n) else "off") for n, l in SETO])
def b_shopt(sh, argv, io):
    args, flags = argv[1:], ""
    while args and args[0].startswith("-") and len(args[0]) > 1:
        flags, args = flags + args[0][1:], args[1:]
    seto_ = "o" in flags
    names = [n for n, l in SETO] if seto_ else list(SHOPT)
    def on(n):
        return seto(sh, n) if seto_ else n in sh.shopts
    def row(n):
        if "p" in flags:
            return ("set %so %s\n" % ("-" if on(n) else "+", n)) if seto_ else "shopt %s %s\n" % ("-s" if on(n) else "-u", n)
        return "%-15s\t%s\n" % (n, "on" if on(n) else "off")
    bad = [a for a in args if a not in names]
    for a in bad:
        io.err("-bash: shopt: %s: invalid shell option name\n" % a)
    good = [a for a in args if a in names]
    if ("s" in flags or "u" in flags) and args:
        for a in good:
            if a == "extglob" and "s" in flags:
                io.err("-bash: shopt: extglob: (the lab's shell has no patterns such as !(*.txt) and @(a|b): this stays off)\n")
                bad.append(a)
            elif seto_:
                switch(sh, key(a), "s" in flags)
            elif "s" in flags:
                sh.shopts.add(a)
            else:
                sh.shopts.discard(a)
        return 1 if bad else 0
    if "s" in flags or "u" in flags:
        return 0, "".join([row(n) for n in names if on(n) == ("s" in flags)])
    status = 1 if bad or [n for n in good if not on(n)] else 0
    return status, "" if "q" in flags else "".join([row(n) for n in (good if args else names)])
# ---- What a word is taken for as a command
_KEYWORDS = ("if", "then", "else", "elif", "fi", "for", "while", "until", "do", "done", "case", "esac", "function", "in", "{", "}", "!", "[[", "]]", "time", "select", "coproc")
def kinds(sh, a, every=False):  # [(what it is, what belongs to that)], and the first one is what the shell takes it for; every: all its files as well
    import _bashb
    out = []
    if a in sh.aliases and sh.table() is not None:
        out.append(("alias", sh.aliases[a]))
    if a in _KEYWORDS:
        out.append(("keyword", None))
    if a in sh.funcs:
        out.append(("function", sh.funcs[a][1]))
    if a in _bashb._PURE:
        out.append(("builtin", None))
    w = _bashb.where(sh, a)
    if w is not None:
        out.append(("file", w))
        if every and w.startswith("/usr/") and w[4:].rsplit("/", 1)[0] in (sh.var("PATH") or "").split(":"):
            out.append(("file", w[4:]))  # (/bin is /usr/bin on a Raspberry Pi, and both are looked into)
    return out
def _said(sh, a, k, every):  # as 'type' words it
    if k[0] == "alias":
        return "%s is aliased to `%s'\n" % (a, k[1])
    if k[0] == "keyword":
        return "%s is a shell keyword\n" % a
    if k[0] == "function":
        return "%s is a function\n%s\n" % (a, k[1])
    if k[0] == "builtin":
        return "%s is a shell builtin\n" % a
    return ("%s is hashed (%s)\n" if a in sh.hashed and not every else "%s is %s\n") % (a, k[1])
def b_type(sh, argv, io):
    args, flags = argv[1:], ""
    while args and args[0].startswith("-") and len(args[0]) > 1:
        flags, args = flags + args[0][1:], args[1:]
    status = 0
    for a in args:
        found = kinds(sh, a, "a" in flags)
        if "P" in flags or ("p" in flags and "a" in flags):
            found = [k for k in found if k[0] == "file"]
        if not found:
            if not [c for c in flags if c in "tpP"]:
                io.err("-bash: type: %s: not found\n" % a)
            status = 1
            continue
        out = ""
        for k in (found if "a" in flags else found[:1]):
            if "t" in flags:
                out += k[0] + "\n"
            elif "p" in flags or "P" in flags:
                out += k[1] + "\n" if k[0] == "file" else ""
            else:
                out += _said(sh, a, k, "a" in flags)
        if out:
            yield out  # (one after the other, so that what is said of a name that is not there comes at its place)
    return status
def b_command(sh, argv, io):
    args = argv[1:]
    while args and args[0] in ("-p", "--"):
        args = args[1:]
    if args and args[0] in ("-v", "-V"):
        status = 1
        for a in args[1:]:
            found = kinds(sh, a)
            if not found:
                if args[0] == "-V":
                    io.err("-bash: command: %s: not found\n" % a)
                continue
            status, k = 0, found[0]
            if args[0] == "-V":
                yield _said(sh, a, k, False)
            else:
                yield "alias %s='%s'\n" % (a, k[1].replace("'", "'\\''")) if k[0] == "alias" else (k[1] if k[0] == "file" else a) + "\n"
        return status
    if not args:
        return 0
    was = sh.funcs
    sh.funcs = {}
    try:
        status = yield from sh.call(args, io)
    finally:
        sh.funcs = was
    return status
def b_hash(sh, argv, io):  # the commands whose files the shell has found already
    import _bashb
    args, flags = argv[1:], ""
    while args and args[0].startswith("-") and len(args[0]) > 1:
        flags, args = flags + args[0][1:], args[1:]
    if "r" in flags:
        sh.hashed.clear()
    status, out = 0, ""
    for a in args:
        w = _bashb.where(sh, a)
        if "d" in flags:
            if a not in sh.hashed:
                io.err("-bash: hash: %s: not found\n" % a)
                status = 1
            sh.hashed.pop(a, None)
        elif "t" in flags:
            if a in sh.hashed:
                out += (a + "\t" if len(args) > 1 else "") + sh.hashed[a][0] + "\n"
            else:
                io.err("-bash: hash: %s: not found\n" % a)
                status = 1
        elif w is None or a in _bashb._PURE:
            if w is None:
                io.err("-bash: hash: %s: not found\n" % a)
                status = 1
        else:
            sh.hashed[a] = [w, 0]
    if not args and "r" not in flags:
        if not sh.hashed:
            return 0, "hash: hash table empty\n"
        if "l" in flags:
            return 0, "".join(["builtin hash -p %s %s\n" % (v[0], k) for k, v in sh.hashed.items()])
        return 0, "hits\tcommand\n" + "".join(["%4d\t%s\n" % (v[1], v[0]) for k, v in sh.hashed.items()])
    return status, out
# ---- Lines into an array
)py" R"py(def b_mapfile(sh, argv, io):
    args, strip, count, skip, origin, stop, unit = argv[1:], False, 0, 0, None, "\n", None
    while args and args[0].startswith("-") and len(args[0]) > 1:
        a, args = args[0], args[1:]
        if a == "--":
            break
        for k, c in enumerate(a[1:]):
            if c == "t":
                strip = True
            elif c in "nsOduCc":
                rest = a[k + 2:]
                if rest == "" and args:
                    rest, args = args[0], args[1:]
                if c in "nsOu" and not rest.lstrip("-").isdigit():
                    io.err("-bash: %s: %s: invalid %s\n" % (argv[0], rest, {"n": "line count", "s": "line count", "O": "array origin", "u": "file descriptor specification"}[c]))
                    return 1
                if c == "n":
                    count = int(rest)
                elif c == "s":
                    skip = int(rest)
                elif c == "O":
                    origin = int(rest)
                elif c == "d":
                    stop = rest[:1] or "\0"
                elif c == "u":
                    unit = rest
                else:
                    io.err("-bash: %s: (the lab's shell does not call a command for every line: -C and -c are not there)\n" % argv[0])
                    return 1
                break
            else:
                io.err("-bash: %s: -%s: invalid option\n%s: usage: %s [-d delim] [-n count] [-O origin] [-s count] [-t] [-u fd] [array]\n" % (argv[0], c, argv[0], argv[0]))
                return 2
    name = args[0] if args else "MAPFILE"
    if not is_name(name):
        io.err("-bash: %s: `%s': not a valid identifier\n" % (argv[0], name))
        return 1
    inp = io.inp
    if unit is not None and unit != "0":
        got = sh.fds.get(int(unit))
        if got is None or got[0] != "r":
            io.err("-bash: %s: %s: invalid file descriptor: Bad file descriptor\n" % (argv[0], unit))
            return 1
        inp = got[1]
    if stop == "\n":
        rows = list(inp.lines())
    else:
        bits = inp.read().split(stop)
        rows = [b + stop for b in bits[:-1]] + ([bits[-1]] if bits[-1] != "" else [])
    rows = rows[skip:]
    if count > 0:
        rows = rows[:count]
    if strip:
        rows = [r[:-1] if r.endswith(stop) else r for r in rows]
    try:
        if origin is None:
            sh.set(name, rows)
        else:
            old = sh.vars.get(name)
            old = list(old) if isinstance(old, list) else ([] if old is None else [old])
            while len(old) < origin:
                old.append(None)
            sh.set(name, old[:origin] + rows + old[origin + len(rows):])
    except Failed as e:
        io.err("-bash: " + e.text + "\n")
        return 1
    return 0
# ---- The folders that were put aside
def _short(sh, path):  # as dirs shows a folder: ~ for the home
    home = sh.var("HOME") or "/home/pi"
    return "~" + path[len(home):] if path == home or path.startswith(home.rstrip("/") + "/") else path
def _shown(sh, flags=""):
    rows = [sh.cwd] + sh.stack
    rows = rows if "l" in flags else [_short(sh, r) for r in rows]
    if "v" in flags:
        return "".join(["%2d  %s\n" % (k, r) for k, r in enumerate(rows)])
    return "\n".join(rows) + "\n" if "p" in flags else " ".join(rows) + "\n"
def _go(sh, io, what, to):  # into this folder, as cd goes; False: it cannot be gone into, and that was said
    path = sh.path(to)
    if not os.path.exists(path) or not os.path.isdir(path) or (path == "/root" and not sh.root):
        io.err("-bash: %s: %s: %s\n" % (what, to, "No such file or directory" if not os.path.exists(path) else "Not a directory" if not os.path.isdir(path) else "Permission denied"))
        return False
    sh.vars["OLDPWD"], sh.cwd = sh.cwd, path
    sh.vars["PWD"] = path
    return True
def b_dirs(sh, argv, io):  # pushd, popd, dirs
    what, args = argv[0], argv[1:]
    quiet = "-n" in args
    args = [a for a in args if a != "-n"]
    if what == "dirs":
        flags = "".join([a[1:] for a in args if a.startswith("-") and not a[1:].isdigit()])
        if "c" in flags:
            del sh.stack[:]
            return 0
        return 0, _shown(sh, flags)
    turn = args[0] if args and len(args[0]) > 1 and args[0][0] in "+-" and args[0][1:].isdigit() else None
    rows = [sh.cwd] + sh.stack
    if what == "popd":
        if not sh.stack:
            io.err("-bash: popd: directory stack empty\n")
            return 1
        k = 0
        if turn is not None:
            k = int(turn[1:]) if turn[0] == "+" else len(rows) - 1 - int(turn[1:])
            if not 0 <= k < len(rows):
                io.err("-bash: popd: %s: directory stack index out of range\n" % turn)
                return 1
        if k == 0:
            to = sh.stack[0]
            if not quiet and not _go(sh, io, "popd", to):
                return 1
            del sh.stack[0]
        else:
            del sh.stack[k - 1]
        return 0, _shown(sh)
    if not args:  # pushd alone: the two on top change places
        if not sh.stack:
            io.err("-bash: pushd: no other directory\n")
            return 1
        here = sh.cwd
        if not _go(sh, io, "pushd", sh.stack[0]):
            return 1
        sh.stack[0] = here
        return 0, _shown(sh)
    if turn is not None:
        if not sh.stack:
            io.err("-bash: pushd: directory stack empty\n")
            return 1
        k = int(turn[1:]) if turn[0] == "+" else len(rows) - 1 - int(turn[1:])
        if not 0 <= k < len(rows):
            io.err("-bash: pushd: %s: directory stack index out of range\n" % turn)
            return 1
        rows = rows[k:] + rows[:k]
        if not _go(sh, io, "pushd", rows[0]):
            return 1
        sh.stack = rows[1:]
        return 0, _shown(sh)
    here = sh.cwd
    if quiet:
        sh.stack.insert(0, sh.path(args[0]))
    elif not _go(sh, io, "pushd", args[0]):
        return 1
    else:
        sh.stack.insert(0, here)
    return 0, _shown(sh)
# ---- The rights that new files are not given
MASK = [0o022]  # what the program that the shells are a part of has been told last (see Shell.run)
def b_umask(sh, argv, io):
    args = [a for a in argv[1:] if a not in ("-S", "-p")]
    words, again = "-S" in argv[1:], "-p" in argv[1:]
    def said(v):
        if words:
            return ("umask -S " if again else "") + ",".join([who + "=" + "".join([c for c, bit in (("r", 4), ("w", 2), ("x", 1)) if not (v >> shift) & bit])
                                                               for who, shift in (("u", 6), ("g", 3), ("o", 0))]) + "\n"
        return ("umask " if again else "") + "%04o\n" % v
    if not args:
        return 0, said(sh.mask)
    a = args[0]
    if a.isdigit():
        if [c for c in a if c in "89"] or int(a, 8) > 0o777:
            io.err("-bash: umask: %s: octal number out of range\n" % a)
            return 1
        value = int(a, 8)
    else:
        may = ~sh.mask & 0o777  # (in words it is said what is allowed, and the mask is what is not)
        for part in a.split(","):
            m = re.fullmatch(r"([ugoa]*)([-+=])([rwx]*)", part)
            if not m:  # (bash reads for whom, then how, then what: it names the first sign that does not fit)
                rest = part.lstrip("ugoa")
                if rest[:1] not in ("-", "+", "="):
                    io.err("-bash: umask: `%s': invalid symbolic mode operator\n" % rest[:1])  # (at the end bash prints a character of the number 0 there, of which a terminal shows nothing)
                else:
                    io.err("-bash: umask: `%s': invalid symbolic mode character\n" % [c for c in rest[1:] if c not in "rwx"][0])
                return 1
            bits = sum([{"r": 4, "w": 2, "x": 1}[c] for c in set(m.group(3))])
            for who in (m.group(1) or "ugo").replace("a", "ugo"):
                shift = {"u": 6, "g": 3, "o": 0}[who]
                if m.group(2) == "=":
                    may = (may & ~(7 << shift)) | (bits << shift)
                elif m.group(2) == "+":
                    may |= bits << shift
                else:
                    may &= ~(bits << shift)
        value = ~may & 0o777
    sh.mask = value  # (the next command is carried out with it: every shell has its own)
    return (0, said(value)) if words else 0
# ---- time PIPELINE, as TIMEFORMAT asks for it
def timed(form, real, user, system):
    out, i = "", 0
    while i < len(form):
        m = re.match(r"%([0-9])?(l)?([RUS])|%P|%%", form[i:]) if form[i] == "%" else None
        if not m:
            out += form[i]
            i += 1
            continue
        i += len(m.group(0))
        if m.group(0) == "%%":
            out += "%"
        elif m.group(0) == "%P":
            out += "%.2f" % (100.0 * (user + system) / real if real > 0 else 0.0)
        else:
            v = {"R": real, "U": user, "S": system}[m.group(3)]
            places = min(3, int(m.group(1))) if m.group(1) else 3
            shown = ("%." + str(places) + "f") % (v % 60 if m.group(2) else v)
            out += ("%dm%ss" % (int(v // 60), shown)) if m.group(2) else shown
    return out
)py", nullptr},
    {"_bashj", kPi, R"py(
import sys, time, _linux
from _bashx import Exit, quote
# The commands of the shell that deal with jobs and signals: jobs, fg, bg, wait, disown, kill, trap.
# (They are listed with the others, in _bashb.)
_SIGNALS = {"HUP": 1, "INT": 2, "QUIT": 3, "ILL": 4, "TRAP": 5, "ABRT": 6, "BUS": 7, "FPE": 8, "KILL": 9, "USR1": 10, "SEGV": 11, "USR2": 12, "PIPE": 13, "ALRM": 14, "TERM": 15,
            "STKFLT": 16, "CHLD": 17, "CONT": 18, "STOP": 19, "TSTP": 20, "TTIN": 21, "TTOU": 22, "URG": 23, "XCPU": 24, "XFSZ": 25, "VTALRM": 26, "PROF": 27, "WINCH": 28,
            "IO": 29, "PWR": 30, "SYS": 31}
_NAMES = dict([(v, k) for k, v in _SIGNALS.items()])
def _job(sh, word, io, what):  # the job that %1, %%, %- or %name names
    sh.reap()
    if word is None or word in ("%", "%%", "%+", "%-"):
        j = sh.job(sh.prev if word == "%-" else sh.cur)
        if j is None:
            io.err("-bash: %s: %s: no such job\n" % (what, word or "current"))
        return j
    if word.startswith("%") and word[1:].isdigit():
        j = sh.job(int(word[1:]))
        if j is not None:
            return j
    elif word.startswith("%"):  # %name: the one that begins so; %?text: the one that has this in it
        found = [j for j in sh.jobs if (word[2:] in j[2] if word.startswith("%?") else j[2].startswith(word[1:]))]
        if len(found) == 1:
            return found[0]
        if found:
            io.err("-bash: %s: %s: ambiguous job spec\n" % (what, word[2:] if word.startswith("%?") else word[1:]))
            return None
    io.err("-bash: %s: %s: no such job\n" % (what, word))
    return None
def b_jobs(sh, argv, io):
    flags = "".join([a[1:] for a in argv[1:] if a.startswith("-")])
    sh.reap()
    sh.sweep()
    rows = sorted(sh.jobs, key=lambda x: x[0])
    if [a for a in argv[1:] if not a.startswith("-")]:
        rows = []
        for a in argv[1:]:
            if not a.startswith("-"):
                j = _job(sh, a if a.startswith("%") else "%" + a, io, "jobs")
                if j is None:
                    return 1
                rows.append(j)
    out = ""
    for j in rows:
        if ("r" in flags and (j[3] is not None or j[4])) or ("s" in flags and not (j[3] is None and j[4])) or ("n" in flags and j[5]):
            continue
        if "p" in flags:
            out += "%d\n" % j[1]
        else:
            out += sh.row(j, "l" in flags)
            j[5] = True  # (told now: one that is over goes, when the shell next looks)
    return 0, out
def b_fg(sh, argv, io):
    j = _job(sh, argv[1] if len(argv) > 1 else None, io, argv[0])
    if j is None:
        return 1
    if j[3] is not None:
        io.err("-bash: %s: job has terminated\n" % argv[0])
        return 1
    group = _linux.group(j[1]) or j[1]
    if argv[0] == "bg":  # one that was stopped goes on, behind the shell
        if not j[4]:
            io.err("-bash: bg: job %d already in background\n" % j[0])
            return 0
        yield "[%d]%s %s &\n" % (j[0], sh.mark(j).strip(), j[2])
        j[4], j[5] = 0, True
        _linux.kill(-group, 18)
        sh.settle()
        return 0
    sh.current(j[0])
    yield j[2] + "\n"
    own = _linux.fore()
    _linux.fore(group)
    try:
        if j[4]:
            j[4] = 0
            _linux.kill(-group, 18)
        status = sh.wait(j[1], True)
    finally:
        _linux.fore(own)
    if status < 0:  # Ctrl+Z again
        status = sh.parks(j[1], j[2], -status)
        sh.tell(io)
        return status
    j[3], j[5] = status, True
    sh.sweep()
    if status == 130:  # (Ctrl+C: what stands behind fg on its line is not done either)
        raise KeyboardInterrupt()
    return status
def b_wait(sh, argv, io):
    args, status = argv[1:], 0
    if args and args[0] == "-n":  # the next one that ends
        while True:
            sh.reap()
            done = [j for j in sorted(sh.jobs, key=lambda x: x[0]) if j[6] and j[3] is not None and not j[5]]
            if done:
                status = done[0][3]
                sh.tell(io, True)
                return status
            if not [j for j in sh.jobs if j[6] and j[3] is None and not j[4]]:
                return 127
            time.sleep(0.01)
    if not args:  # all that run behind the shell; it tells of each as it ends, as a shell at the keys does
        while True:
            sh.reap()
            one = None
            for j in sorted(sh.jobs, key=lambda x: x[0]):
                if j[6] and j[3] is None and j[4]:
                    io.err("-bash: wait: warning: job %d[%d] stopped\n" % (j[0], j[1]))
                elif j[6] and j[3] is None:
                    one = j
                    break
            if one is None:
                break
            try:
                sh.seen(one, sh.ask(one[1], True))
            except ChildProcessError:
                sh.seen(one, 0)
            sh.tell(io, True)
        sh.tell(io, True)  # (one that has ended a moment ago, as after kill: a real shell would still have found it running, and told)
        for j in sh.jobs:
            if j[3] is not None:
                j[5] = True
        sh.sweep()
        return 0
    for a in args:
        if a.startswith("%"):
            j = _job(sh, a, io, "wait")
            if j is None:
                return 127
            pid = j[1]
        elif a.isdigit():
            pid = int(a)
        else:
            io.err("-bash: wait: `%s': not a pid or valid job spec\n" % a)
            return 2
        known = [j for j in sh.jobs if j[1] == pid and j[6]]
        try:
            if known and known[0][3] is not None:
                status = known[0][3]
            elif not known and pid in sh.loose:  # (one that it has let go)
                raise ChildProcessError()
            else:
                r = sh.ask(pid, True)
                status = r if r >= 0 else 128 - r  # (stopped: the shell does not wait on)
                if known:
                    sh.seen(known[0], r)
        except ChildProcessError:
            io.err("-bash: wait: pid %d is not a child of this shell\n" % pid)
            status = 127
        sh.tell(io, True)
    return status
def b_disown(sh, argv, io):  # the shell forgets a job: it runs on, and nothing more is told of it
    flags, words = [a for a in argv[1:] if a in ("-h", "-a", "-r")], [a for a in argv[1:] if a not in ("-h", "-a", "-r")]
    sh.reap()
    if "-a" in flags or ("-r" in flags and not words):
        gone = [j for j in sh.jobs if "-a" in flags or (j[3] is None and not j[4])]
    elif not words:
        j = _job(sh, None, io, "disown")
        if j is None:
            return 1
        gone = [j]
    else:
        gone = []
        for a in words:
            found = [j for j in sh.jobs if a.isdigit() and j[1] == int(a)]
            j = found[0] if found else _job(sh, a if a.startswith("%") else "%" + a, io, "disown")
            if j is None:
                return 1
            gone.append(j)
    if "-h" in flags:  # (it stays in the list, and is only not ended with the shell: nothing ends with the lab's shell anyway)
        return 0
    for j in gone:
        if j in sh.jobs:
            if j[3] is None:
                sh.loose.append(j[1])
            j[3], j[5] = j[3] or 0, True
    sh.sweep()
    return 0
def signal_number(word):  # 9, KILL, SIGKILL
    w = word.upper()
    if w.isdigit():
        return int(w)
    if w.startswith("SIG"):
        w = w[3:]
    return _SIGNALS.get(w)
def b_kill(sh, argv, io):
    args, sig = argv[1:], 15
    if args and args[0] in ("-l", "-L"):
        if len(args) > 1:  # kill -l 9, kill -l TERM, kill -l 130 (what a program ended with)
            out, status = "", 0
            for a in args[1:]:
                n = signal_number(a)
                if a.isdigit() and (int(a) & 127) in _NAMES and int(a) < 256:
                    out += _NAMES[int(a) & 127] + "\n"
                elif not a.isdigit() and n is not None:
                    out += "%d\n" % n
                else:
                    io.err("-bash: kill: %s: invalid signal specification\n" % a)
                    status = 1
            return status, out
        names = [(n, "SIG" + _NAMES[n]) for n in sorted(_NAMES)] + [(34 + k, "SIGRTMIN" + ("+%d" % k if k else "")) for k in range(16)] + [(50 + k, "SIGRTMAX" + ("-%d" % (14 - k) if k < 14 else "")) for k in range(15)]
        out = ""
        for k, (n, name) in enumerate(names):
            out += "%2d) %s" % (n, name) + ("\n" if k % 5 == 4 else "\t")
        return 0, out + ("" if len(names) % 5 == 0 else "\n")
    if args and args[0] == "-s" and len(args) > 1:
        sig, args = signal_number(args[1]), args[2:]
    elif args and args[0] == "-n" and len(args) > 1:
        sig, args = signal_number(args[1]), args[2:]
    elif args and args[0].startswith("-") and args[0] != "--" and not (args[0][1:].isdigit() and len(args) == 1):
        sig, args = signal_number(args[0][1:]), args[1:]
    if args and args[0] == "--":
        args = args[1:]
    if sig is None:
        io.err("-bash: kill: %s: invalid signal specification\n" % argv[1])
        return 1
    if not args:
        io.err("kill: usage: kill [-s sigspec | -n signum | -sigspec] pid | jobspec ... or kill -l [sigspec]\n")
        return 2
    status = 0
    for a in args:
        if a.startswith("%"):  # a job: all that belongs to it
            j = _job(sh, a, io, "kill")
            if j is None:
                status = 1
                continue
            group = _linux.group(j[1]) or j[1]
            if j[3] is not None:
                io.err("-bash: kill: (%d) - No such process\n" % j[1])
                status = 1
            elif not _linux.kill(-group, sig):
                _linux.kill(j[1], sig)
            if j[3] is None and j[4] and sig in (1, 15):  # (one that is stopped hears of it only when it goes on)
                _linux.kill(-group, 18)
            if j[3] is None and j[4] and sig == 18:  # (as bg: it runs, and there is nothing to tell)
                j[4], j[5] = 0, True
            continue
        else:
            try:
                pid = int(a)
            except ValueError:
                io.err("-bash: kill: %s: arguments must be process or job IDs\n" % a)
                status = 1
                continue
        if pid == sh.pid and (sh.nested or sig == 2):  # a signal for itself
            keys = [k for k, v in _SIGNALS.items() if v == sig]
            what = sh.traps.get(keys[0]) if keys and sig not in (9, 19) else None
            if what == "":  # (it does not want to hear of it)
                continue
            if what is not None and sig != 2:  # something is to be done then: after this command
                sh.due.append(keys[0])
            elif sig == 2 and (what is not None or not sh.nested):
                raise KeyboardInterrupt()
            elif sig not in (0, 17, 18, 23, 28):  # a script ends itself
                raise Exit(128 + sig)
        elif pid == 1 and not sh.root:
            io.err("-bash: kill: (1) - Operation not permitted\n")
            status = 1
        elif not _linux.kill(pid, sig):
            io.err("-bash: kill: (%d) - No such process\n" % pid)
            status = 1
    return status
)py" R"py(def b_trap(sh, argv, io):
    args = argv[1:]
    if args and args[0] == "-l":
        return b_kill(sh, ["kill", "-l"], io)
    if not args or args[0] == "-p":
        return 0, "".join(["trap -- %s %s\n" % (quote(v), k if k == "EXIT" else "SIG" + k) for k, v in sorted(sh.traps.items())])
    what, names = args[0], args[1:]
    if not names or (signal_number(what) is not None and what.isdigit()):
        what, names = "-", args
    for n in names:
        key = "EXIT" if n in ("0", "EXIT") else None
        if key is None:
            num = signal_number(n)
            for k, v in _SIGNALS.items():
                if v == num:
                    key = k
        if key is None:
            io.err("-bash: trap: %s: invalid signal specification\n" % n)
            return 1
        if what == "-":
            sh.traps.pop(key, None)
        else:
            sh.traps[key] = what
        if key not in ("EXIT", "DEBUG", "ERR", "RETURN", "KILL", "STOP") and sh.deep == 0 and not sh.nested:  # the system has to know what this program does with the signal
            import signal
            num = _SIGNALS[key]
            if what == "":
                signal.signal(num, signal.SIG_IGN)
            elif what == "-":
                signal.signal(num, signal.SIG_IGN if sh.keys and num in (3, 15) else signal.SIG_DFL)
            elif num != 2:
                signal.signal(num, _later(sh, key))
            else:
                signal.signal(num, signal.SIG_DFL)
    return 0
def _later(sh, key):  # the signal is noted, and what was to be done is done when the command at work is over; at the prompt: at once
    def hear(number, frame):
        if sh.asking and sh.io is not None:
            sys.stdout.write("\n")
            sh.pour(sh.trapped(key, sh.io), sh.io, "-bash")
            sys.stdout.write(sh.var("PS1") if sh.var("PS1") is not None and "\\" not in sh.var("PS1") else sh.prompt())
        else:
            sh.due.append(key)
    return hear
)py", nullptr},
    {"_init", kPi, R"py(
import os, re, time, _core, _linux
# The first program of the system (PID 1): it starts the services, keeps them running, and does what cron is there for.
# It is there only if there is something for it to do. systemctl and journalctl use what is defined here.
WANTS = "/etc/systemd/system/multi-user.target.wants"
JOURNAL = "/var/log/journal/system.journal"
CRON = "/var/spool/cron/crontabs"
PLACES = ("/etc/systemd/system", "/run/systemd/system", "/usr/lib/systemd/system")
SHELL = "import _bash\n_bash.main()\n"
# The services of the system itself: (what it is, does it run?, is it started when the system starts?, its number)
BUILT = {"cron.service": ("Regular background program processing daemon", True, "enabled", 655), "ssh.service": ("OpenBSD Secure Shell server", False, "disabled", 0),
         "NetworkManager.service": ("Network Manager", True, "enabled", 702), "wpa_supplicant.service": ("WPA supplicant", True, "enabled", 718),
         "systemd-journald.service": ("Journal Service", True, "static", 312), "systemd-udevd.service": ("Rule-based Manager for Device Events and Files", True, "static", 350),
         "systemd-timesyncd.service": ("Network Time Synchronization", True, "enabled", 0), "dbus.service": ("D-Bus System Message Bus", True, "static", 0),
         "bluetooth.service": ("Bluetooth service", True, "enabled", 0), "getty@tty1.service": ("Getty on tty1", True, "enabled", 1102), "avahi-daemon.service": ("Avahi mDNS/DNS-SD Stack", True, "enabled", 0),
         "rc-local.service": ("/etc/rc.local Compatibility", False, "static", 0), "pigpiod.service": ("Daemon required to control GPIO pins via pigpio", False, "disabled", 0)}
def full(name):
    return name if "." in name.rsplit("/", 1)[-1] else name + ".service"
def parse(text):  # the settings of a unit file: "Section.Name" -> all that were given, in their order
    out, section, held = {}, None, ""
    for raw in text.splitlines():
        line = held + raw.strip()
        held = ""
        if line.endswith("\\"):
            held = line[:-1] + " "
            continue
        if not line or line[0] in "#;":
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
        elif "=" in line and section:
            k, v = line.split("=", 1)
            key = section + "." + k.strip()
            out[key] = ([] if v.strip() == "" else out.get(key, []) + [v.strip()])
    return out
def load(name):  # what a unit is: {"path", "keys", "built"}, or None
    for p in PLACES:
        path = p + "/" + name
        if os.path.isfile(path):
            try:
                f = open(path)
                try:
                    text = f.read()
                finally:
                    f.close()
            except (OSError, UnicodeDecodeError):
                continue
            return {"path": path, "keys": parse(text), "built": False, "text": text}
    if name == "rc-local.service" and os.path.isfile("/etc/rc.local"):
        return {"path": "/usr/lib/systemd/system/rc-local.service", "built": False, "text": "[Unit]\nDescription=/etc/rc.local Compatibility\n[Service]\nType=oneshot\nExecStart=/etc/rc.local start\nRemainAfterExit=yes\n",
                "keys": {"Unit.Description": ["/etc/rc.local Compatibility"], "Service.Type": ["oneshot"], "Service.ExecStart": ["/etc/rc.local start"], "Service.RemainAfterExit": ["yes"]}}
    if name in BUILT:
        return {"path": "/usr/lib/systemd/system/" + name, "keys": {"Unit.Description": [BUILT[name][0]]}, "built": True, "text": "[Unit]\nDescription=%s\n" % BUILT[name][0]}
    return None
def first(u, key, default=None):
    v = u["keys"].get(key)
    return v[-1] if v else default
def up():  # s that the system has been on
    return _linux.up()
def state(name):  # (active, sub, pid, since, code, result, restarts)
    note = _linux.note("unit:" + name)
    if note:
        p = (note.split("\t") + [""] * 7)[:7]
        return p[0], p[1], int(p[2] or 0), float(p[3] or 0), p[4], p[5], int(p[6] or 0)
    boot = time.time() - up() + min(9.0, 0.6 * _linux.up(True))  # (what the system has by itself is started in its first seconds: before the prompt is there)
    if name in BUILT and BUILT[name][1]:
        return "active", "running", BUILT[name][3], boot, "", "", 0
    return "inactive", "dead", 0, 0.0, "", "", 0
def enabled(name, u=None):  # enabled, disabled, static
    if os.path.exists(WANTS + "/" + name):
        return "enabled"
    if name in BUILT and not os.path.exists("/etc/systemd/system/" + name):
        return BUILT[name][2] if not _linux.note("off:" + name) else "disabled"
    u = u or load(name)
    return "disabled" if u and (u["keys"].get("Install.WantedBy") or u["keys"].get("Install.RequiredBy") or u["keys"].get("Install.Alias")) else "static"
def words(line):  # the words of ExecStart= as systemd cuts them
    out, cur, i, has, quote = [], "", 0, False, None
    while i < len(line):
        c = line[i]
        if quote:
            if c == quote:
                quote = None
            elif c == "\\" and quote == '"' and i + 1 < len(line):
                i += 1
                cur += {"n": "\n", "t": "\t"}.get(line[i], line[i])
            else:
                cur += c
        elif c in "'\"":
            quote, has = c, True
        elif c == "\\" and i + 1 < len(line):
            i += 1
            cur += line[i]
        elif c in " \t":
            if cur or has:
                out.append(cur)
            cur, has = "", False
        else:
            cur += c
        i += 1
    if cur or has:
        out.append(cur)
    return out
def seconds(text, default):
    if text is None:
        return default
    if text.strip() == "infinity":
        return 1e18
    total, any = 0.0, False
    for m in re.finditer(r"(\d+\.?\d*)\s*(us|ms|s|sec|m|min|h|hr|d|)", text):
        total += float(m.group(1)) * {"us": 1e-6, "ms": 0.001, "s": 1, "sec": 1, "": 1, "m": 60, "min": 60, "h": 3600, "hr": 3600, "d": 86400}[m.group(2)]
        any = True
    return total if any else default
# How grave systemd takes a line of its own to be, in syslog's numbers (3 an error, 4 a warning, 5 notable, 6 for information): the line is
# kept with it in front, in the way in which a service's own program may say it ("<3>..."), and  journalctl -p  chooses by it.
def graded(text):
    if text.startswith("Failed to start ") or ": Failed at step " in text:
        return "<3>" + text
    if ": Failed with result " in text or text.endswith(": Start request repeated too quickly.") or " process exited, code=killed" in text:
        return "<4>" + text
    if " process exited, code=" in text or ": Unable to locate executable " in text:
        return "<5>" + text
    return text
def killed(code):  # a signal has ended it, as a shell counts that: 128 and the signal's number. (systemd's own numbers, such as 203/EXEC, lie above all of these.)
    return 128 < code < 193
def result(code):  # how systemd names what a program has ended with
    names = {0: "SUCCESS", 1: "FAILURE", 2: "INVALIDARGUMENT", 3: "NOTIMPLEMENTED", 4: "NOPERMISSION", 5: "NOTINSTALLED", 6: "NOTCONFIGURED", 7: "NOTRUNNING", 203: "EXEC", 200: "CHDIR"}
    if killed(code):
        return "code=killed, signal=%s" % {1: "HUP", 2: "INT", 3: "QUIT", 6: "ABRT", 9: "KILL", 10: "USR1", 12: "USR2", 13: "PIPE", 15: "TERM"}.get(code - 128, str(code - 128))
    return "code=exited, status=%d/%s" % (code, names.get(code, "n/a"))
def cron_command(line):  # (the command, what it reads): a % ends the command, and what follows is given to it to read, each further % a new line; \% is a per-cent sign
    parts, cur, k = [], "", 0
    while k < len(line):
        if line[k] == "\\" and line[k + 1:k + 2] == "%":
            cur, k = cur + "%", k + 2
        elif line[k] == "%":
            parts.append(cur)
            cur, k = "", k + 1
        else:
            cur, k = cur + line[k], k + 1
    parts.append(cur)
    return parts[0], ("\n".join(parts[1:]) + "\n" if len(parts) > 1 else None)
def cron_line(line):  # (when, command): when is "@reboot", or the five fields; None: it is no entry
    line = line.strip()
    if not line or line.startswith("#") or re.match(r"[A-Za-z_][A-Za-z0-9_]*\s*=", line):
        return None
    if line.startswith("@"):
        p = line.split(None, 1)
        short = {"@hourly": "0 * * * *", "@daily": "0 0 * * *", "@midnight": "0 0 * * *", "@weekly": "0 0 * * 0", "@monthly": "0 0 1 * *", "@yearly": "0 0 1 1 *", "@annually": "0 0 1 1 *"}
        return None if len(p) < 2 else ("@reboot", p[1]) if p[0] == "@reboot" else (short[p[0]].split(), p[1]) if p[0] in short else None
    p = line.split(None, 5)
    return (p[:5], p[5]) if len(p) == 6 else None
def cron_fits(field, value, low, names=None):
    for part in field.split(","):
        step = 1
        if "/" in part:
            part, s = part.split("/", 1)
            step = int(s) if s.isdigit() and int(s) > 0 else 1
        if part == "*":
            a, b = low, 999
        elif "-" in part:
            a, b = part.split("-", 1)
            a, b = int(a) if a.isdigit() else -1, int(b) if b.isdigit() else -1
        else:
            part = (names or {}).get(part.lower()[:3], part)
            a = b = int(part) if str(part).isdigit() else -1
        if a <= value <= b and (value - a) % step == 0:
            return True
    return False
)py" R"py(def span(ms):  # a time as systemd writes it: 41ms, 1.500s, 1min 2.345s
    ms = int(max(0, ms))
    out = []
    for size, unit in ((3600000, "h"), (60000, "min"), (1000, "s"), (1, "ms")):
        if ms < size:
            continue
        if ms < 60000 and ms % size and size == 1000:
            out.append("%d.%03d%s" % (ms // size, ms % size, unit))
            ms = 0
        else:
            out.append("%d%s" % (ms // size, unit))
            ms %= size
    return " ".join(out) or "0"
def cpu_of(name):  # ms of the processor's time that a service had had when its program ended; None: the system has not noted any
    p = (_linux.note("unit:" + name) or "").split("\t")
    return int(p[7]) if len(p) > 7 and p[7].isdigit() else None
def ident(x):  # 32 digits that stand for one start of something
    import hashlib
    return hashlib.md5(str(x).encode()).hexdigest()
def quote(w):
    return w if re.fullmatch(r"[\w@%+=:,./-]+", w) else "'" + w.replace("'", "'\\''") + "'"
class Init:
    def __init__(self):
        self.units = {}    # name -> what is known of it
        self.pids = {}     # the number of a program -> (its unit, what it is there for)
        self.timers = []   # (when, what, name)
        self.streams = {}
        self.pipes = {}
    def rec(self, name):
        if name not in self.units:
            self.units[name] = {"def": None, "pid": 0, "starts": [], "asker": None, "stopping": False, "restarts": 0, "steps": [], "again": False, "cpu": 0, "why": "", "last": (0, 1),
                                "quick": False}
        return self.units[name]
    def stream(self, unit, who=None):
        key = unit + ("\t" + who if who else "")
        if key not in self.streams:
            self.streams[key] = _linux.file(JOURNAL, key)
        return self.streams[key]
    def log(self, text, unit="init.scope"):
        _linux.write(self.stream(unit), graded(text) + "\n")
    def tell(self, unit, who, pid, text):  # a line of the journal that another program than systemd has said
        s = _linux.file(JOURNAL, "%s\t%s\t%d" % (unit, who, pid))
        _linux.write(s, (graded(text) if who.startswith("(") else text) + "\n")
        _linux.shut(s)
    def unable(self, name, path, why):  # what the program that systemd has split off for a service says when it cannot become that service's own
        who = "(%s)" % path.rsplit("/", 1)[-1][:13]
        return [(who, "%s: Unable to locate executable '%s': %s" % (name, path, why)), (who, "%s: Failed at step EXEC spawning %s: %s" % (name, path, why))]
    def define(self, name):
        r = self.rec(name)
        if r["def"] is None:
            r["def"] = load(name)
            _linux.note("unit-read:" + name, "%.3f" % time.time())
        return r["def"]
    def named(self, name, u=None):
        u = u or self.define(name)
        d = first(u, "Unit.Description") if u else None
        return "%s - %s" % (name, d) if d else name
    def set(self, name, active, sub, pid=0, code="", why=""):
        _linux.note("unit:" + name, "\t".join([active, sub, str(pid), "%.3f" % time.time(), str(code), why, str(self.rec(name)["restarts"]), str(self.rec(name)["cpu"])]))
    def answer(self, name, status, text=""):
        r = self.rec(name)
        if r["asker"] is not None:
            _linux.post(r["asker"], "init %d\t%s" % (status, text))
            r["asker"] = None
    # ---- One service
    def start(self, name, asker=None):
        r = self.rec(name)
        r["asker"] = asker if asker is not None else r["asker"]
        u = self.define(name)
        if u is None:
            return self.answer(name, 5, "Failed to start %s: Unit %s not found." % (name, name))
        if r["pid"]:
            return self.answer(name, 0)
        self.timers = [t for t in self.timers if not (t[1] == "restart" and t[2] == name)]
        if u["built"]:
            self.set(name, "active", "running", BUILT[name][3] or 400 + len(name))
            return self.answer(name, 0)
        lines = u["keys"].get("Service.ExecStart", [])
        kind = first(u, "Service.Type", "simple")
        if not lines or (len(lines) > 1 and kind != "oneshot"):
            self.log("%s: Service has %s. Refusing." % (name, "no ExecStart=, ExecStop=, or SuccessAction=" if not lines else "more than one ExecStart= setting, which is only allowed for Type=oneshot services"), name)
            self.set(name, "inactive", "dead", 0, "", "bad-setting")
            return self.answer(name, 1, "Failed to start %s: Unit %s has a bad unit file setting.\nSee system logs and 'systemctl status %s' for details." % (name, name, name))
        now = _linux.now()
        r["starts"] = [t for t in r["starts"] if now - t < seconds(first(u, "Unit.StartLimitIntervalSec"), 10.0)] + [now]
        if len(r["starts"]) > int(first(u, "Unit.StartLimitBurst", "5") or 5) and r["again"]:
            # (What it failed with before stays its result, as systemd has it: only a service that ended well each time has "hit the limit".)
            why = r["why"] or "start-limit-hit"
            self.log("%s: Start request repeated too quickly." % name, name)
            self.log("%s: Failed with result '%s'." % (name, why), name)
            self.log("Failed to start %s." % self.named(name, u), name)
            self.set(name, "failed", "failed", r["last"][0] if r["why"] else 0, r["last"][1] if r["why"] else 1, why)
            return self.answer(name, 1, "Job for %s failed.\nSee \"systemctl status %s\" and \"journalctl -xeu %s\" for details." % (name, name, name))
        r["again"], r["cpu"], r["why"] = False, 0, ""
        r["steps"] = [("pre", x) for x in u["keys"].get("Service.ExecStartPre", [])] + [("main", x) for x in (lines if kind == "oneshot" else lines[-1:])]
        r["stopping"] = False
        # A service of the simple kind runs as soon as its program has been started: it has no time of starting, and systemd names none.
        r["quick"] = kind in ("simple", "idle") and r["steps"][0][0] == "main"
        if not r["quick"]:
            self.log("Starting %s..." % self.named(name, u), name)
            self.set(name, "activating", "start", 0)
        self.step(name)
    def step(self, name):  # the next of the programs that a start is made of
        r, u = self.rec(name), self.define(name)
        kind = first(u, "Service.Type", "simple")
        what, line = r["steps"].pop(0)
        last = not r["steps"]
        soft = line[:1] in "-@+!:" and "-" in line[:3]
        argv = words(line.lstrip("-@+!:"))
        user = first(u, "Service.User", "root")
        home = "/root" if user == "root" else "/home/pi"
        cwd = first(u, "Service.WorkingDirectory", "/").lstrip("-")
        cwd = home if cwd == "~" else cwd
        env = {"LANG": "en_GB.UTF-8", "PATH": "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", "HOME": home, "LOGNAME": user, "USER": user, "SHELL": "/bin/bash" if user != "root" else "/bin/sh",
               "INVOCATION_ID": ident(time.time()), "JOURNAL_STREAM": "8:%d" % (12000 + len(self.pids))}
        for f in u["keys"].get("Service.EnvironmentFile", []):
            try:
                for l in open(f.lstrip("-")).read().splitlines():
                    if "=" in l and not l.strip().startswith("#"):
                        env[l.split("=", 1)[0].strip()] = l.split("=", 1)[1].strip().strip("\"'")
            except OSError:
                pass
        for e in u["keys"].get("Service.Environment", []):
            for w in words(e):
                if "=" in w:
                    env[w.split("=", 1)[0]] = w.split("=", 1)[1]
        argv = [re.sub(r"\$\{(\w+)\}|\$(\w+)", lambda m: env.get(m.group(1) or m.group(2), ""), w) for w in argv]
        outs = []
        for key in ("Service.StandardOutput", "Service.StandardError"):
            v = first(u, key, "journal" if key.endswith("Output") else "inherit")
            if v == "inherit":
                outs.append(outs[0] if outs else self.stream(name))
            elif v in ("null",):
                outs.append(-1)
            elif v.startswith("append:") or v.startswith("file:") or v.startswith("truncate:"):
                path = v.split(":", 1)[1]
                try:
                    open(path, "a" if v.startswith("append:") else "w").close()
                    outs.append(_linux.file(path))
                except OSError:
                    outs.append(-1)
            elif v in ("tty", "journal+console", "kmsg+console"):
                outs.append(0)
            else:
                outs.append(self.stream(name))
        wrong, said, lost = None, [], 0  # (said: what the program that could not begin tells the journal itself, as (who, what); lost: its number)
        if not argv:
            wrong = (203, "")
        elif not os.path.isdir(cwd):
            who = "(%s)" % argv[0].rsplit("/", 1)[-1][:13]
            said = [(who, "%s: Changing to the requested working directory failed: No such file or directory" % name),
                    (who, "%s: Failed at step CHDIR spawning %s: No such file or directory" % (name, argv[0]))]
            wrong = (200, "")
        else:
            prog = argv[0].rsplit("/", 1)[-1]
            if prog in ("env",) and len(argv) > 1:
                argv = argv[1:]
                prog = argv[0].rsplit("/", 1)[-1]
            if prog in ("python3", "python", "python3.13"):
                started, code = ["python3"] + argv[1:], None
            elif prog in ("bash", "sh", "dash"):
                started, code = argv, SHELL
            elif "/" in argv[0] and not os.path.exists(argv[0]):
                said, wrong = self.unable(name, argv[0], "No such file or directory"), (203, "")
            elif "/" in argv[0] and os.path.isfile(argv[0]) and not os.access(argv[0], 1) and not argv[0].startswith("/usr/"):
                said, wrong = self.unable(name, argv[0], "Permission denied"), (203, "")
            else:
                started, code = ["bash", "-c", " ".join([quote(w) for w in argv])], SHELL
        if wrong is None:
            pid = _linux.spawn(started, code, -1, outs[0], outs[1], cwd, [k + "=" + v for k, v in env.items()], 0, None, 0, user == "root")
            if not isinstance(pid, int):
                said = [(started[0], line) for line in pid[1].splitlines()]
                wrong, lost = (pid[0], pid[1]), pid[2]
        if wrong is not None:
            lost = lost or _linux.number()
            # As far as systemd can tell, a service of the simple kind has started: what went wrong shows in the journal and in its status.
            quick = r["quick"] and what == "main"
            if quick:
                self.log("Started %s." % self.named(name, u), name)
                self.answer(name, 0)
            for who, text in said:
                self.tell(name, who, lost, text)
            if what == "pre" and soft:
                return self.step(name) if r["steps"] else self.answer(name, 0)
            r["pid"] = 0
            # (python3 had begun before it found that its file is not there; the others never got as far as being the service's program)
            took = {"PI5": 12, "PIZERO": 45}.get(_core.board(), 25) if said and said[0][0] == "python3" else 2
            return self.ended_unit(name, lost, wrong[0], what, start=not quick, cpu=took)
        self.pids[pid] = (name, what if last and kind != "oneshot" else "step")
        r["pid"], r["began"], r["what"] = pid, _linux.now(), what
        if last and kind != "oneshot":
            self.log("Started %s." % self.named(name, u), name)
            self.set(name, "active", "running", pid)
            self.answer(name, 0)
)py" R"py(    def ended_unit(self, name, pid, code, what, start=False, cpu=0):
        r, u = self.rec(name), self.define(name)
        kind = first(u, "Service.Type", "simple") if u else "simple"
        r["pid"] = 0
        r["cpu"] += cpu
        asked = r["stopping"]
        if what == "step" and code == 0 and r["steps"] and not asked:
            return self.step(name)
        if what == "step" and code == 0 and not asked:  # a oneshot service has done what it is for
            if first(u, "Service.RemainAfterExit", "no") in ("yes", "true", "1", "on"):
                self.log("Finished %s." % self.named(name, u), name)
                self.set(name, "active", "exited", pid, 0)
            else:
                self.log("%s: Deactivated successfully." % name, name)
                self.log("Finished %s." % self.named(name, u), name)
                self.set(name, "inactive", "dead", pid, 0)
                if r["cpu"] > 1000:
                    self.log("%s: Consumed %s CPU time." % (name, span(r["cpu"])), name)
            return self.answer(name, 0)
        failed = code != 0 and not (asked and code in (143, 130, 137, 129))
        r["why"], r["last"] = (("signal" if killed(code) else "exit-code") if failed else ""), (pid, code)
        if failed:
            self.log("%s: %s process exited, %s" % (name, "Main" if what != "pre" else "Control", result(code)), name)
            self.log("%s: Failed with result '%s'." % (name, r["why"]), name)
        else:
            self.log("%s: Deactivated successfully." % name, name)
        if asked:
            self.log("Stopped %s." % self.named(name, u), name)
        elif failed and (r["asker"] is not None or what != "main" or start):
            self.log("Failed to start %s." % self.named(name, u), name)
        if r["cpu"] > 1000:  # (systemd finds this worth a line from a second on)
            self.log("%s: Consumed %s CPU time." % (name, span(r["cpu"])), name)
        again = first(u, "Service.Restart", "no") if u else "no"
        restart = not asked and (again == "always" or (again == "on-failure" and code != 0) or (again == "on-abnormal" and killed(code)) or (again == "on-success" and code == 0) or (again == "on-abort" and killed(code)))
        if restart:
            r["restarts"] += 1
            r["again"] = True
            wait = seconds(first(u, "Service.RestartSec"), 0.1)
            self.set(name, "activating", "auto-restart", pid, code, "signal" if killed(code) else "exit-code")
            self.timers.append((_linux.now() + wait, "restart", name))
        elif failed:
            self.set(name, "failed", "failed", pid, code, "signal" if killed(code) else "exit-code")
        else:
            self.set(name, "inactive", "dead", pid, code)
        if r["asker"] is not None:
            if asked and r.get("then"):
                then, r["then"] = r["then"], None
                return self.start(name)
            self.answer(name, 1 if failed else 0, "Job for %s failed because the control process exited with error code.\nSee \"systemctl status %s\" and \"journalctl -xeu %s\" for details." % (name, name, name) if failed else "")
    def stop(self, name, asker=None, then=None):
        r = self.rec(name)
        r["asker"], r["then"] = asker, then
        self.timers = [t for t in self.timers if not (t[1] == "restart" and t[2] == name)]
        u = self.define(name)
        if u is None:
            return self.answer(name, 5, "Failed to stop %s: Unit %s not loaded." % (name, name))
        if u["built"]:
            self.set(name, "inactive", "dead", 0, 0)
            if then:
                r["then"] = None
                return self.start(name)
            return self.answer(name, 0)
        if not r["pid"]:
            if state(name)[0] != "inactive":
                self.log("Stopped %s." % self.named(name, u), name)
                self.set(name, "inactive", "dead", 0, 0)
            if then:
                r["then"] = None
                return self.start(name)
            return self.answer(name, 0)
        r["stopping"] = True
        self.log("Stopping %s..." % self.named(name, u), name)
        self.set(name, "deactivating", "stop-sigterm", r["pid"])
        sig = {"SIGINT": 2, "SIGTERM": 15, "SIGKILL": 9, "SIGHUP": 1}.get(first(u, "Service.KillSignal", "SIGTERM"), 15)
        _linux.kill(-r["pid"], sig)
        _linux.kill(r["pid"], sig)
        self.timers.append((_linux.now() + min(seconds(first(u, "Service.TimeoutStopSec"), 90.0), 90.0), "kill", name))
    # ---- What comes in
    def ended(self, pid, code, cpu=0):
        _linux.wait(pid, False)
        if pid in self.pipes:  # a job of cron: what it has said goes nowhere, as on a real system without mail
            pipe, who = self.pipes.pop(pid)
            if _linux.read(pipe, False):
                _linux.write(self.stream("cron.service", "CRON\t%d" % pid), "(CRON) info (No MTA installed, discarding output)\n")
            _linux.shut(pipe)
        if pid not in self.pids:
            return
        name, what = self.pids.pop(pid)
        if name is not None and self.rec(name)["pid"] == pid:
            self.ended_unit(name, pid, code, what, cpu=cpu)
    def asked(self, asker, verb, name):
        if verb == "reload":  # daemon-reload: the unit files are read anew
            for r in self.units.values():
                r["def"] = None
            for n in _linux.notes("unit-read:"):
                _linux.note(n, "")
            return _linux.post(asker, "init 0\t")
        if verb == "cron":
            self.cron_read()
            return _linux.post(asker, "init 0\t")
        if verb == "start":
            self.rec(name)["starts"] = []
            return self.start(name, asker)
        if verb == "stop":
            return self.stop(name, asker)
        if verb == "restart":
            self.rec(name)["starts"] = []
            return self.stop(name, asker, True)
        if verb == "down":  # the system goes down: everything that runs is asked to end first
            for n, r in self.units.items():
                if r["pid"]:
                    self.stop(n)
            return _linux.post(asker, "init 0\t")
        _linux.post(asker, "init 1\tUnknown command verb '%s'." % verb)
    def due(self, what, name):
        r = self.rec(name) if what != "cron" else None
        if what == "restart":
            self.log("%s: Scheduled restart job, restart counter is at %d." % (name, r["restarts"]), name)
            self.start(name)
        elif what == "kill" and r["pid"] and r["stopping"]:
            self.log("%s: State 'stop-sigterm' timed out. Killing." % name, name)
            _linux.kill(-r["pid"], 9)
            _linux.kill(r["pid"], 9)
        elif what == "cron":
            self.cron_tick()
    # ---- cron
    def cron_read(self):
        self.tables = []
        for user in ("pi", "root"):
            try:
                text = open(CRON + "/" + user).read()
            except OSError:
                continue
            for line in text.splitlines():
                e = cron_line(line)
                if e:
                    self.tables.append((user, e[0], e[1]))
        timed = [t for t in self.tables if t[1] != "@reboot"]
        self.timers = [t for t in self.timers if t[1] != "cron"]
        if timed:
            self.timers.append((_linux.now() + 60.0 - time.time() % 60.0 + 0.001, "cron", ""))
    def cron_run(self, user, line):
        pipe = _linux.pipe()
        home = "/root" if user == "root" else "/home/pi"
        env = ["HOME=" + home, "LOGNAME=" + user, "USER=" + user, "PATH=/usr/bin:/bin", "SHELL=/bin/sh", "LANG=en_GB.UTF-8"]
        command, reads = cron_command(line)
        pid = _linux.spawn(["sh", "-c", command], SHELL, -1 if reads is None else reads, pipe, pipe, home, env, 0, None, 0, user == "root")
        if isinstance(pid, int):
            self.pipes[pid] = (pipe, user)
            _linux.write(self.stream("cron.service", "CRON\t%d" % pid), "(%s) CMD (%s)\n" % (user, line))
        else:
            _linux.shut(pipe)
    def cron_tick(self):
        now = time.localtime()
        names_m = {"jan": 1, "feb": 2, "mar": 3, "apr": 4, "may": 5, "jun": 6, "jul": 7, "aug": 8, "sep": 9, "oct": 10, "nov": 11, "dec": 12}
        names_d = {"sun": 0, "mon": 1, "tue": 2, "wed": 3, "thu": 4, "fri": 5, "sat": 6}
        dow = (now[6] + 1) % 7
        for user, when, line in self.tables:
            if when == "@reboot":
                continue
            try:
                day = cron_fits(when[2], now[2], 1) and cron_fits(when[4].replace("7", "0"), dow, 0, names_d) if when[2] == "*" or when[4] == "*" else cron_fits(when[2], now[2], 1) or cron_fits(when[4].replace("7", "0"), dow, 0, names_d)
                if cron_fits(when[0], now[4], 0) and cron_fits(when[1], now[3], 0) and cron_fits(when[3], now[1], 1, names_m) and day:
                    self.cron_run(user, line)
            except ValueError:
                pass
        self.timers.append((_linux.now() + 60.0 - time.time() % 60.0 + 0.001, "cron", ""))
    # ---- The whole of it
)py" R"py(    def boot(self):
        _linux.write(_linux.file(JOURNAL, "-- boot --"), "boot\n")
        self.log("systemd 257.8-1~deb13u2 running in system mode (+PAM +AUDIT +SELINUX +APPARMOR +IMA +SMACK +SECCOMP +GCRYPT -GNUTLS +OPENSSL +ACL +BLKID +CURL +ELFUTILS +FIDO2 +IDN2 -IDN +IPTC +KMOD +LIBCRYPTSETUP +LIBFDISK +PCRE2 +PWQUALITY +P11KIT +QRENCODE +TPM2 +BZIP2 +LZ4 +XZ +ZLIB +ZSTD -BPF_FRAMEWORK -XKBCOMMON +UTMP +SYSVINIT +LIBARCHIVE)")
        self.log("Detected architecture arm64.")
        self.log("Hostname set to <%s>." % (open("/etc/hostname").read().strip() or "raspberrypi"))
        if os.path.isfile("/etc/rc.local") and os.access("/etc/rc.local", 1):
            self.start("rc-local.service")
        try:
            wanted = sorted(os.listdir(WANTS))
        except OSError:
            wanted = []
        for name in wanted:
            if name.endswith(".service") and name not in BUILT:
                self.start(name)
        self.log("Reached target multi-user.target - Multi-User System.")
        self.cron_read()
        for user, when, line in self.tables:
            if when == "@reboot":
                self.cron_run(user, line)
    def run(self):
        while True:
            now = _linux.now()
            due = [t for t in self.timers if t[0] <= now]
            if due:
                self.timers = [t for t in self.timers if t[0] > now]
                for t in due:
                    self.due(t[1], t[2])
                continue
            msg = _linux.mail(min([t[0] for t in self.timers]) - now if self.timers else None)
            if msg is None:
                continue
            p = msg.split(" ", 3)
            if p[0] == "exit" and len(p) > 2:
                self.ended(int(p[1]), int(p[2]), int(p[3]) if len(p) > 3 and p[3].isdigit() else 0)
            elif p[0] == "ask" and len(p) > 2:
                self.asked(int(p[1]), p[2], p[3] if len(p) > 3 else "")
def main():
    try:
        os.makedirs("/var/log/journal", exist_ok=True)
    except OSError:
        pass
    init = Init()
    init.tables = []
    if "late" not in _core.argv():
        init.boot()
    init.run()
)py", nullptr},
    {"_shell", kPi, R"py(
import os, time, json, _linux
# What a program of a Raspberry Pi runs besides itself. On a computer that has the lab's Linux every command is a program of its own,
# with a number of its own, beside the one that started it; anywhere else (_shell0) a command is only asked what it would answer.
PIPE, STDOUT, DEVNULL = -1, -2, -3
_BASH = "import _bash\n_bash.main()\n"
def linux():  # what this program is to its system; None: there is none
    try:
        return _linux.me()
    except OSError:
        return None
def python(name):
    return name.rsplit("/", 1)[-1] in ("python", "python3", "python3.13")
def found(name):  # whether there is a command of this name
    if "/" in name:
        return os.path.isfile(name) and os.access(name, 1)
    for d in os.environ.get("PATH", "/usr/local/bin:/usr/bin:/bin").split(":"):
        if d and os.path.isfile(d + "/" + name):
            return True
    return False
def plain(x):
    return x.decode() if isinstance(x, (bytes, bytearray)) else x if isinstance(x, str) else os.fspath(x)
def begin(cmd, shell=False, stdin=None, stdout=None, stderr=None, cwd=None, env=None):
    # Starts it: (its number, the stream to write to it, the one to read from it, the one to read its mistakes from; None: there is none)
    me, more = _linux.me(), None
    if shell:
        argv, code = ["/bin/sh", "-c"] + ([plain(cmd)] if isinstance(cmd, (str, bytes, bytearray)) else [plain(c) for c in cmd]), _BASH
    else:
        argv = [plain(cmd)] if isinstance(cmd, (str, bytes, bytearray)) else [plain(c) for c in cmd]
        if not argv:
            raise IndexError("list index out of range")
        if not found(argv[0]):
            if "/" in argv[0] and os.path.isfile(argv[0]):
                raise PermissionError(13, "Permission denied: %r" % argv[0])
            raise FileNotFoundError(2, "No such file or directory: %r" % argv[0])
        code = None if python(argv[0]) else _BASH
        if code:  # (its words go as they are: nothing of them is a pattern or a variable)
            more = "\x01argv=" + json.dumps(argv)
    ins = outs = errs = None
    if isinstance(stdin, (str, bytes, bytearray)):
        feed = plain(stdin)
    elif stdin == PIPE:
        ins = feed = _linux.pipe()
        _linux.hold(ins)
    elif stdin == DEVNULL:
        feed = -1
    elif stdin is None or isinstance(stdin, int):
        feed = stdin
    else:  # a file that was opened: all that is left of it
        feed = plain(stdin.read())
    def way(to):
        if to is None or isinstance(to, int):
            return to
        if hasattr(to, "flush"):
            to.flush()
        return _linux.file(os.path.abspath(to.name)) if hasattr(to, "name") else None
    if stdout == PIPE:
        out = outs = _linux.pipe()
    else:
        out = -1 if stdout == DEVNULL else way(stdout)
    if stderr == PIPE:
        err = errs = _linux.pipe()
    elif stderr == STDOUT:
        err = out if out is not None else me[4][1]
    else:
        err = -1 if stderr == DEVNULL else way(stderr)
    given = None
    if env is not None or more is not None:
        given = ["%s=%s" % (k, v) for k, v in env.items()] if env is not None else list(me[3])
        if more is not None:
            given.append(more)
    pid = _linux.spawn(argv, code, feed, out, err, os.fspath(cwd) if cwd is not None else None, given, me[2] if stdin is None else 0)
    if not isinstance(pid, int):
        for s in (ins, outs, errs):
            if s is not None:
                _linux.shut(s)
        if pid[0] == 2:
            raise FileNotFoundError(2, pid[1])
        raise OSError(11, pid[1])
    return pid, ins, outs, errs
class Reads:  # the end of a pipe that this program reads from: what the other one writes
    def __init__(self, stream, text=True):
        self.stream, self.text, self.held, self.closed = stream, text, "", False
    def more(self, block=True):  # False: it is at its end
        if self.stream is None:
            return False
        s = _linux.read(self.stream, block)
        if s is None:
            return True
        if s == "":
            _linux.shut(self.stream)
            self.stream = None
            return False
        self.held += s
        return True
    def _as(self, s):
        return s if self.text else s.encode()
    def read(self, n=-1):
        if n is None or n < 0:
            while self.more():
                pass
            s, self.held = self.held, ""
        else:
            while len(self.held) < n and self.more():
                pass
            s, self.held = self.held[:n], self.held[n:]
        return self._as(s)
    def readline(self, limit=-1):
        while "\n" not in self.held and self.more():
            pass
        k = self.held.find("\n")
        s, self.held = (self.held, "") if k < 0 else (self.held[:k + 1], self.held[k + 1:])
        return self._as(s)
    def readlines(self, hint=-1):
        return [self._as(l) for l in self.read().decode().splitlines(True)] if not self.text else self.read().splitlines(True)
    def __iter__(self):
        return self
    def __next__(self):
        s = self.readline()
        if not s:
            raise StopIteration
        return s
    def readable(self):
        return True
    def fileno(self):
        return self.stream if self.stream is not None else -1
    def close(self):
        if self.stream is not None:
            _linux.shut(self.stream)
            self.stream = None
        self.closed = True
    def __enter__(self):
        return self
    def __exit__(self, *a):
        self.close()
class Writes:  # the end of a pipe that this program writes into: what the other one reads
    def __init__(self, stream, text=True):
        self.stream, self.text, self.closed = stream, text, False
    def write(self, data):
        if self.stream is None:
            raise ValueError("write to closed file")
        if not _linux.write(self.stream, plain(data)):
            raise BrokenPipeError(32, "Broken pipe")
        return len(data)
    def writelines(self, all):
        for l in all:
            self.write(l)
    def flush(self):
        pass
    def writable(self):
        return True
    def fileno(self):
        return self.stream if self.stream is not None else -1
    def close(self):
        if self.stream is not None:
            _linux.drop(self.stream)
            self.stream = None
        self.closed = True
    def __enter__(self):
        return self
    def __exit__(self, *a):
        self.close()
def run(cmd, shell=False):  # what it writes, what it writes of a mistake, what it ends with
    if linux() is None:
        import _shell0
        return _shell0.run(cmd, shell)
    pid, ins, outs, errs = begin(cmd, shell, DEVNULL if not shell else None, PIPE, PIPE)
    out, wrong = Reads(outs).read(), Reads(errs).read()
    return out, wrong, _linux.wait(pid)
def system(cmd):
    if linux() is None:
        import _shell0
        return _shell0.system(cmd)
    import sys
    sys.stdout.flush()
    pid, ins, outs, errs = begin(cmd, True)
    return _linux.wait(pid) << 8
class _Popen(Reads):  # os.popen(): close() tells what the command has ended with
    def __init__(self, cmd):
        pid, ins, outs, errs = begin(cmd, True, None, PIPE, None)
        Reads.__init__(self, outs)
        self.pid = pid
    def close(self):
        while self.more():
            pass
        Reads.close(self)
        status = _linux.wait(self.pid)
        return status << 8 if status else None
class _Pinto(Writes):
    def __init__(self, cmd):
        pid, ins, outs, errs = begin(cmd, True, PIPE, None, None)
        Writes.__init__(self, ins)
        self.pid = pid
    def close(self):
        Writes.close(self)
        status = _linux.wait(self.pid)
        return status << 8 if status else None
def popen(cmd, mode="r"):
    if linux() is None:
        import _shell0, io
        return io.StringIO(_shell0.run(cmd, True)[0])
    if mode not in ("r", "w"):
        raise ValueError("invalid mode %r" % mode)
    return _Popen(cmd) if mode == "r" else _Pinto(cmd)
)py", nullptr},
    {"_repl", kPi, R"py(
import sys, _core, _linux
# python3 without a file: it asks line by line, and shows what an expression gives.
_OPEN, _CLOSE = "([{", ")]}"
def state(text):  # (brackets that are still open, inside a text of three quotes?, does the last line end a block's head or go on?)
    depth, i, n, triple, last = 0, 0, len(text), None, ""
    while i < n:
        c = text[i]
        if triple:
            if text.startswith(triple, i):
                triple, i = None, i + 3
                continue
            i += 2 if c == "\\" else 1
            continue
        if c == "#":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if c in "'\"":
            if text.startswith(c * 3, i):
                triple, i = c * 3, i + 3
                continue
            i += 1
            while i < n and text[i] != c and text[i] != "\n":
                i += 2 if text[i] == "\\" else 1
            i += 1
            last = c
            continue
        if c in _OPEN:
            depth += 1
        elif c in _CLOSE:
            depth -= 1
        if c == "\n":
            last = last if depth > 0 else ""
        elif c not in " \t":
            last = c
        i += 1
    return depth, triple is not None, last
def ask():  # what was typed, all lines of it; None: nothing more comes
    sys.stdout.write(">>> ")
    text = _core.typed()
    if text == "":
        return None
    text = text.rstrip("\n")
    if text.strip() == "":
        return ""
    block = text.lstrip().split(" ")[0].split(":")[0].split("(")[0] in ("if", "while", "for", "def", "class", "with", "try", "async")
    while True:
        depth, triple, last = state(text)
        lines = text.split("\n")
        if depth > 0 or triple or lines[-1].rstrip().endswith("\\"):
            pass
        elif last == ":" or lines[0].lstrip().startswith("@") or block:
            block = True
            if len(lines) > 1 and lines[-1].strip() == "":
                return "\n".join(lines[:-1]) + "\n"
        else:
            return text
        sys.stdout.write("... ")
        more = _core.typed()
        if more == "":
            return text + "\n"
        text += "\n" + more.rstrip("\n")
def wrong(e, syntax=False):
    name = type(e).__name__
    text = str(e)
    if isinstance(e, SyntaxError):
        sys.stderr.write("  File \"<stdin>\", line 1\nSyntaxError: %s\n" % text)
    else:
        sys.stderr.write("Traceback (most recent call last):\n  File \"<stdin>\", line 1, in <module>\n%s%s\n" % (name, ": " + text if text else ""))
def piped():
    return _linux.me()[4][0] != 0
def hello():
    print("Python 3.13.5 (main, Jun 25 2025, 18:55:22) [GCC 14.2.0] on linux")
    print("Type \"help\", \"copyright\", \"credits\" or \"license\" for more information.")
def pieces(text):  # a line's commands, where ; parts them outside quotes and brackets
    out, depth, quote, start, i = [], 0, "", 0, 0
    while i < len(text):
        c = text[i]
        if quote:
            if c == "\\":
                i += 1
            elif c == quote:
                quote = ""
        elif c in "'\"":
            quote = c
        elif c == "#":
            break
        elif c in _OPEN:
            depth += 1
        elif c in _CLOSE:
            depth -= 1
        elif c == ";" and depth == 0:
            out.append(text[start:i])
            start = i + 1
        i += 1
    out.append(text[start:])
    return [p.strip() for p in out if p.strip()]
def main(quiet=False):
    if piped():  # a program that comes through a pipe is run as a whole, and nothing is asked
        text = sys.stdin.read()
        try:
            exec(text)
        except SystemExit:
            raise
        except BaseException as e:
            wrong(e)
            sys.exit(1)
        return
    if not quiet:
        hello()
    while True:
        try:
            text = ask()
        except KeyboardInterrupt:
            sys.stdout.write("\nKeyboardInterrupt\n")
            continue
        if text is None:
            sys.stdout.write("\n")
            return
        if text.strip() == "":
            continue
        if text.strip() in ("help", "help()", "copyright", "credits", "license", "license()"):
            print("(This is the lab's own Python: type a line and it is carried out. exit() or Ctrl+D ends it. The libraries it has are listed in the lab's help, on the page about programs.)")
            continue
        if text.strip() in ("exit", "quit"):  # (the prompt of Python 3.13 takes these words themselves)
            return
        try:
            if "\n" not in text:
                first = text.split(None, 1)[0].rstrip(":") if text.split() else ""
                for one in ([text] if first in ("if", "for", "while", "def", "class", "with", "try", "async") else pieces(text)):
                    try:
                        value = eval(one)
                    except SyntaxError:
                        exec(one)
                    else:
                        if value is not None:
                            print(repr(value))
                            exec("_ = " + repr(value)) if isinstance(value, (int, float, str, bool)) else None
            else:
                exec(text)
        except SystemExit:
            raise
        except KeyboardInterrupt:
            sys.stderr.write("Traceback (most recent call last):\n  File \"<stdin>\", line 1, in <module>\nKeyboardInterrupt\n")
        except MemoryError as e:
            sys.stderr.write("(the lab's Python has kept as many different lines as it can in one run: start python3 again)\n")
            return
        except BaseException as e:
            wrong(e)
)py", nullptr},
};

}  // namespace

const std::vector<Book>& linuxBooks() { return kBooks; }
// The commands that lie in /usr/bin and /usr/sbin, in the order of the alphabet.
const std::vector<std::string>& linuxCommands() {
    static const std::vector<std::string> kAll = {
        "[", "adduser", "apropos", "apt", "apt-cache", "apt-get", "aptitude", "arch", "arp", "awk", "base64", "basename", "bash", "bc", "cal", "cat",
        "chgrp", "chmod", "chown", "chromium", "chromium-browser", "chsh", "clear", "cmp", "column", "comm", "cp", "crontab", "curl", "cut", "date",
        "depmod", "df", "diff", "dir", "dirname", "dmesg", "dpkg", "dtoverlay", "dtparam", "du", "echo", "ed", "egrep", "emacs", "env", "expand",
        "expr", "factor", "false", "fgrep", "file", "find", "firefox", "fold", "free", "ftp", "gawk", "geany", "getconf", "getent", "git",
        "gpiodetect", "gpioget", "gpioinfo", "gpiomon", "gpioset", "grep", "groups", "halt", "head", "hexdump", "host", "hostname", "htop",
        "i2cdetect", "i2cdump", "i2cget", "i2cset", "id", "ifconfig", "info", "insmod", "ip", "ir-ctl", "ir-keytable", "iwconfig", "iwgetid",
        "iwlist", "joe", "journalctl", "kill", "killall", "ldconfig", "less", "libcamera-hello", "libcamera-jpeg", "libcamera-still", "libcamera-vid",
        "ln", "logger", "ls", "lsb_release", "lsblk", "lscpu", "lsmod", "lsusb", "lxterminal", "man", "mawk", "mcedit", "md5sum", "mkdir", "mktemp",
        "modprobe", "more", "mount", "mv", "nano", "nawk", "nc", "ncal", "netcat", "netstat", "nl", "nmcli", "nohup", "nproc", "nslookup", "od",
        "partprobe", "passwd", "paste", "pcmanfm", "pgrep", "pico", "pidof", "pigpiod", "pinctrl", "ping", "pinout", "pip", "pip3", "pipx", "pkill",
        "poweroff", "printenv", "printf", "ps", "pwd", "python", "python3", "python3.13", "raspi-config", "raspi-gpio", "raspistill", "raspivid",
        "readlink", "realpath", "reboot", "reset", "rev", "rfkill", "rm", "rmdir", "rmmod", "rpi-eeprom-update", "rpi-update", "rpicam-hello",
        "rpicam-jpeg", "rpicam-raw", "rpicam-still", "rpicam-vid", "rsync", "scp", "screen", "sed", "seq", "service", "sftp", "sh", "sha1sum",
        "sha256sum", "shuf", "shutdown", "sleep", "snap", "sort", "ss", "ssh", "ssh-keygen", "startx", "stat", "stty", "su", "sudo", "svn", "swapoff",
        "swapon", "sync", "systemctl", "tac", "tail", "tee", "telnet", "test", "thonny", "timedatectl", "timeout", "tmux", "top", "touch", "tput",
        "tr", "true", "truncate", "tty", "udevadm", "uname", "uniq", "uptime", "useradd", "usermod", "vcgencmd", "vi", "vim", "visudo", "w", "watch",
        "wc", "wget", "whatis", "which", "who", "whoami", "xargs", "xdg-open", "xrandr", "xxd", "yes",
    };
    return kAll;
}
bool linuxCommand(const std::string& name) { return std::binary_search(linuxCommands().begin(), linuxCommands().end(), name); }
// Those of them that Raspberry Pi OS keeps in /usr/sbin.
bool linuxSbin(const std::string& name) {
    static const std::vector<std::string> kSbin = {
        "adduser", "arp", "depmod", "halt", "i2cdetect", "i2cdump", "i2cget", "i2cset", "ifconfig", "insmod", "iwconfig", "iwgetid", "iwlist",
        "ldconfig", "lsmod", "modprobe", "partprobe", "poweroff", "reboot", "rfkill", "rmmod", "service", "shutdown", "swapoff", "swapon", "useradd",
        "usermod", "visudo",
    };
    return std::binary_search(kSbin.begin(), kSbin.end(), name);
}

}  // namespace ckt
