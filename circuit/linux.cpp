// =============================================================================
//  circuit/linux.cpp  -  what a Raspberry Pi has around its programs (see linux.hpp)
// =============================================================================
#include "linux.hpp"
#include "air.hpp"
#include "buses.hpp"
#include "modules.hpp"
#include "script.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ckt {

namespace {

constexpr double kQuantum = 2e-5;   // s: so far one program may get ahead of another that is behind it
constexpr double kSeenThrough = 0.1;  // s: so long at most a signal waits for a program's conversation over a bus to be over
constexpr int    kFirst   = 1289;   // the number of the program that the computer starts with,
constexpr int    kLogin   = 1140;   // and of the shell at its terminal
constexpr size_t kMost    = 48;     // programs at once
constexpr double kSmall   = 0.002;  // s: so long a small program of the system takes to begin
constexpr size_t kJournal = 200000; // bytes: the journal is kept below this
constexpr size_t kSpare   = 8;      // so many machines of helpers that have ended are kept for the next ones
constexpr char   kEnd     = '\x04'; // Ctrl+D among what was typed

// What a real system has running besides: the lab does their work itself, and shows them so that the list looks as it does there.
const struct {
    int         pid, parent;
    bool        root;
    const char* line;
} kOthers[] = {{1, 0, true, "/sbin/init"}, {2, 0, true, "[kthreadd]"}, {312, 1, true, "/usr/lib/systemd/systemd-journald"}, {350, 1, true, "/usr/lib/systemd/systemd-udevd"},
              {655, 1, true, "/usr/sbin/cron -f"}, {702, 1, true, "/usr/sbin/NetworkManager --no-daemon"}, {718, 1, true, "/usr/sbin/wpa_supplicant -u -s -O DIR=/run/wpa_supplicant GROUP=netdev"},
              {1102, 1, true, "/bin/login -f"}, {kLogin, 1102, false, "-bash"}};

// python3 itself needs a moment before the first line of a program: about what the boards take for "python3 -c pass".
double pythonStarts(const Pace& p) { return std::strcmp(p.board, "PI5") == 0 ? 0.012 : std::strcmp(p.board, "PIZERO") == 0 ? 0.045 : 0.025; }

}  // namespace

System::System(Machine& first, PinHost& pins, const Pace& pace) : first_(first), pins_(pins), pace_(pace) {
    first_.system = this, first_.pid = kFirst;
    screenWide_ = std::clamp(pace.screenWide, 20, 500), screenHigh_ = std::clamp(pace.screenHigh, 4, 200);
    begin(0.0, true);
}
System::~System() {
    tasks_.clear(), spare_.clear();  // (their machines before everything that these still know of)
}

void System::begin(double t, bool starts) {
    tasks_.clear(), streams_.clear(), notes_.clear(), held_.clear();
    boardBuses.reset(), lateStop_ = false;
    next_ = kFirst + 1, fore_ = kFirst, shell_ = shown_ = 0, now_ = t, down_ = false, starts_ = starts;
    // A circuit begins with its computers on: this one had been so for a minute. One that has started itself anew counts from the moment at which
    // it went down for that, and it is back as soon as its part's "Time to start" says: at once, unless somebody has set that.
    const bool again = pins_.origin().cause == 3;
    since_ = t, had_ = again ? std::max(0.0, t - pins_.origin().when) : 61.0;
    load_[0] = again ? 0.0 : 0.12, load_[1] = again ? 0.0 : 0.08, load_[2] = again ? 0.0 : 0.05, loadAt_ = t, loadSum_ = gone_ = 0.0;
    auto a = std::make_unique<Task>();
    a->pid = a->group = kFirst, a->parent = kLogin, a->m = &first_, a->argv = {"python3", "main.py"}, a->began = a->markAt[0] = a->markAt[1] = t;
    a->over = a->asked = !starts;
    tasks_.push_back(std::move(a));
    first_.typedOver = false, first_.status = 0;
}

bool System::single() const { return tasks_.size() == 1; }

std::vector<System::Seen> System::seen() const {
    std::vector<Seen> all;
    for (const auto& t : tasks_) {
        if (t->over || !t->m || t->m->over) continue;
        Seen s;
        s.pid = t->pid, s.parent = t->parent, s.group = t->group, s.root = t->root, s.real = true, s.busy = !t->stopped && t->m->atWork(now_ + kSmall), s.helper = t->helper;
        s.stopped = t->stopped != 0;
        s.argv = t->argv, s.began = t->began, s.input = t->fd[0];
        // What the processor has done for it, and its share of the last second or two: a program with several threads can have more than one core.
        const double span = now_ - t->markAt[0];
        s.thought = t->m->thought;
        s.threads = 0;
        for (const auto& f : t->m->fibers) s.threads += f->done ? 0 : 1;
        s.threads = std::max(1, s.threads);
        if (span > 1e-3) s.share = std::clamp((s.thought - t->markOf[0]) / span, 0.0, static_cast<double>(std::max<size_t>(1, t->m->fibers.size())));
        all.push_back(std::move(s));
    }
    for (const auto& o : kOthers) {
        if (std::any_of(all.begin(), all.end(), [&](const Seen& s) { return s.pid == o.pid; })) continue;
        Seen s;
        s.pid = s.group = o.pid, s.parent = o.parent, s.root = o.root, s.began = since_ - had_, s.input = o.pid == kLogin ? 0 : -1;
        for (const char* p = o.line; *p;) {
            const char* const end = std::strchr(p, ' ') ? std::strchr(p, ' ') : p + std::strlen(p);
            s.argv.emplace_back(p, end);
            p = *end ? end + 1 : end;
        }
        all.push_back(std::move(s));
    }
    std::sort(all.begin(), all.end(), [](const Seen& a, const Seen& b) { return a.pid < b.pid; });
    return all;
}

System::Task* System::task(int pid) {
    for (auto& t : tasks_)
        if (t->pid == pid) return t.get();
    return nullptr;
}
System::Stream* System::stream(int id) {
    const auto k = streams_.find(id);
    return k == streams_.end() ? nullptr : &k->second;
}

const Machine& System::shown() const {
    for (const auto& t : tasks_)
        if (t->pid == shown_ && t->m) return *t->m;
    return first_;
}

// ---- Who goes on -------------------------------------------------------------------------------------------------------------
double System::clock() const {
    double c = kForever;
    for (const auto& t : tasks_)
        if (!t->over && !t->stopped) c = std::min(c, t->m->clock());
    return c;
}
bool System::busy() const {
    return std::any_of(tasks_.begin(), tasks_.end(), [](const std::unique_ptr<Task>& t) { return !t->over && !t->stopped && t->m->busy; });
}
bool System::over() const {
    return std::all_of(tasks_.begin(), tasks_.end(), [](const std::unique_ptr<Task>& t) { return t->over || t->m->over; });
}
void System::begins(double patience) {
    patience_ = patience;
    for (auto& t : tasks_)
        if (!t->over) t->m->patience = patience;
}
void System::stir(double at) {
    for (auto& t : tasks_)
        if (!t->over) t->m->stir(at);
}
void System::park(Fiber& f) {
    f.parked = f.clock;
    naps(f, kForever);
}


double System::run(double until) {
    now_ = until;
    for (;;) {
        reap();
        for (size_t i = 0; i < tasks_.size(); ++i) {  // the signals that have waited for a conversation over a bus to end
            Task& t = *tasks_[i];
            if (t.late.empty() || t.over || !t.m) continue;
            const double at = std::max(t.began, std::min(t.m->clock(), now_));
            if (onBus(*t.m) && at < t.lateBy) continue;
            const std::vector<int> waited = std::move(t.late);
            t.late.clear();
            for (const int n : waited)
                if (!t.over) signal(t, n, at, true);
        }
        // The one that is furthest behind goes on, and no further than a little beyond the next one: so what they do to the
        // pins, and to each other, happens in the right order.
        Task*  a     = nullptr;
        double least = kForever, other = kForever;
        for (auto& t : tasks_) {
            // One that was stopped waits until somebody lets it go on. (In the middle of a conversation over a bus it goes on until
            // that is over, as the real system's driver does: or every other program would wait for the bus as long as it is stopped.)
            if (t->over || (t->stopped && !onBus(*t->m))) continue;
            const double c = t->m->clock();
            if (c < least) other = least, least = c, a = t.get();
            else other = std::min(other, c);
        }
        if (!a || least >= until) break;
        const double to = std::min(until, other + kQuantum);
        a->m->busy      = false;
        const double did = a->m->run(to);
        if (did < kForever) until = std::min(until, did);  // (nobody can look at the circuit beyond what has been done to it)
        if (a->m->busy) break;
        if (did >= kForever && !a->m->over && a->m->clock() < to) break;  // it has to look at the circuit first
    }
    reap();
    return kForever;  // (the board knows by itself what was done to its pins)
}

void System::close(Task& t, double at) {
    t.over = true, t.ended = at, t.status = t.m ? t.m->status : t.status;
    // What the processor has done for it stays known: to the one that started it (time, a service's "CPU:"), and for the load.
    if (t.m) t.thought = t.m->thought;
    gone_ += t.thought;
    if (Task* const p = task(t.parent); p && p != &t) p->kin += t.thought + t.kin;
    if (t.m) offBus(*t.m, std::max(at, now_));  // (a thread of it may have been in the middle of a conversation over a bus)
    if (Air* const air = t.m ? pins_.air() : nullptr) {  // what it was saying over the network is over with it: who listened hears that
        for (int k : t.m->sockets) air->close(k, at);
        t.m->sockets.clear();
    }
    for (int k = 1; k <= 2; ++k) drop(t.fd[k], at);
    if (Stream* const s = stream(t.fd[0]); s && s->reader == t.pid) {
        s->heard = false, s->reader = 0, s->data.clear();
        if (s->writers <= 0) streams_.erase(t.fd[0]);
    }
    if (t.pid == shell_) shell_ = 0;
    if (Task* const p = task(t.parent); p && !p->over && p->pid == 1) p->mail.push_back("exit " + std::to_string(t.pid) + " " + std::to_string(t.status) + " " + std::to_string(std::llround(1000.0 * (t.thought + t.kin))));
    // Its machine goes, unless it is the one to look at. A helper's is kept for the next one of its kind.
    if (t.own && t.pid != shown_) {
        if (t.helper && !t.code.empty() && spare_.size() < kSpare && t.m->mistake.text.empty()) spare_.emplace_back(std::move(t.code), std::move(t.own));
        t.own.reset(), t.m = nullptr;
    }
    stir(at);
}

void System::reap() {
    for (size_t i = 0; i < tasks_.size(); ++i) {
        Task& t = *tasks_[i];
        if (!t.over && t.m->over) close(t, std::max(t.began, std::min(t.m->left(), now_)));  // (never later than now: who waits for it goes on at this time)
    }
    // Those that nobody will ask about go: their parent has fetched what they ended with, or is gone itself. (Who goes is decided while the list
    // is whole: asking for a parent walks through it, and must not meet a place that has just been emptied.)
    std::vector<size_t> out;
    for (size_t i = 1; i < tasks_.size(); ++i) {
        const Task& t = *tasks_[i];
        if (!t.over || t.pid == shown_) continue;
        const Task* const p = task(t.parent);
        if (t.asked || !p || p->over) out.push_back(i);
    }
    for (size_t k = out.size(); k-- > 0;) tasks_.erase(tasks_.begin() + static_cast<std::ptrdiff_t>(out[k]));
}
void System::did(const Machine& m, double s) {
    if (Task* const t = of(m)) t->kin += s;
    gone_ += s;
}
double System::allWork() const {
    double sum = gone_;
    for (const auto& t : tasks_)
        if (!t->over) sum += t->m->thought;
    return sum;
}

bool linuxOpen = false;

// ---- Beginnings and ends -----------------------------------------------------------------------------------------------------
int System::spawn(const Start& how, std::string& wrong) {
    lost_ = 0;
    if (down_) return wrong = "the system is going down", -1;
    if (tasks_.size() >= kMost) return wrong = "fork: retry: Resource temporarily unavailable", -1;
    auto t = std::make_unique<Task>();
    t->pid = lost_ = how.pid ? how.pid : next_++;
    Pace                     pace = pace_;
    std::string              text, title;
    std::vector<std::string> args;
    bool                     own = false;  // it is the computer's own program, run once more
    if (!how.code.empty()) {
        // The system's own programs are quick: what they take is counted where they say so.
        text = how.code, t->helper = true, args = how.argv;
        pace.instruction = 2e-9, pace.boot = kSmall;
    } else {
        pace.boot = pythonStarts(pace_);
        size_t k     = 1;
        bool   quiet = false;  // -q: the prompt does not say which Python it is
        for (; k < how.argv.size(); ++k) {
            const std::string& a = how.argv[k];
            if (a.size() == 2 && a[0] == '-' && std::strchr("uBOEsSIqP", a[1])) quiet = quiet || a[1] == 'q';
            else if ((a == "-W" || a == "-X") && k + 1 < how.argv.size()) ++k;
            else break;
        }
        if (k < how.argv.size() && how.argv[k] == "-c") {
            if (k + 1 >= how.argv.size()) return wrong = "Argument expected for the -c option\nusage: python3 [option] ... [-c cmd | -m mod | file | -] [arg] ...", -2;
            text = how.argv[k + 1] + "\n", title = "<string>", args.assign(how.argv.begin() + static_cast<std::ptrdiff_t>(k) + 1, how.argv.end()), args[0] = "-c";
        } else if (k < how.argv.size() && how.argv[k][0] == '-' && how.argv[k] != "-") {
            return wrong = "Unknown option: " + how.argv[k].substr(0, 2) + "\nusage: python3 [option] ... [-c cmd | -m mod | file | -] [arg] ...", -2;
        } else if (k < how.argv.size() && how.argv[k] != "-") {
            Machine at(pins_, pace_, Language::Python);  // (only to ask where the file is)
            at.files = first_.files, at.disk = first_.disk, at.where = how.cwd, at.asRoot = how.root;
            const std::string* const s = fileNamed(at, how.argv[k]);
            if (!s) {
                const std::string& n = how.argv[k];
                const std::string  from = how.cwd.empty() ? "/home/pi" : how.cwd[0] == '/' ? how.cwd : "/home/pi/" + how.cwd;
                return wrong = "python3: can't open file '" + (n[0] == '/' ? n : from + "/" + n) + "': [Errno 2] No such file or directory", -2;
            }
            text = *s, title = how.argv[k], own = plainPath(at, how.argv[k]) == "main.py";
            args.assign(how.argv.begin() + static_cast<std::ptrdiff_t>(k), how.argv.end());
        } else {
            text = quiet ? "import _repl\n_repl.main(True)\n" : "import _repl\n_repl.main()\n", title = "<stdin>";
            if (k < how.argv.size()) args.assign(how.argv.begin() + static_cast<std::ptrdiff_t>(k), how.argv.end());  // python3 - one two
            else args = {""};
        }
    }
    std::unique_ptr<Machine> m;
    if (t->helper) {
        t->code = text;
        const auto k = std::find_if(spare_.begin(), spare_.end(), [&text](const std::pair<std::string, std::unique_ptr<Machine>>& s) { return s.first == text; });
        if (k != spare_.end()) m = std::move(k->second), spare_.erase(k);
    }
    const bool again = m != nullptr;  // (it is translated already, and start() makes everything else new)
    if (!again) m = std::make_unique<Machine>(pins_, pace, Language::Python);
    m->system = this, m->pid = t->pid, m->files = first_.files, m->disk = first_.disk, m->where = how.cwd, m->tacit = true, m->patience = patience_;
    m->asRoot = t->root = how.root, m->sealed = t->helper && !linuxOpen, m->keptBack = how.keptBack;
    m->title = own ? std::string() : title, m->started = std::move(args);
    if (!t->helper) {  // (its mistakes are shown as Python shows them)
        m->traced = true, m->listing = text;
        m->listedAs = title.empty() || title[0] == '<' ? title : plainPath(*m, title);
        if (!m->listedAs.empty() && m->listedAs[0] != '/' && m->listedAs[0] != '<') m->listedAs = "/home/pi/" + m->listedAs;
    }
    m->typedOver = false;
    ScriptError error;
    bool        good = again;
    try {
        if (!again) good = compilePython(text, *m, error);
    } catch (const Trouble& what) {
        error = {1, what.text};
    } catch (const Full& what) {
        error = {1, what.text};
    }
    if (!good) {
        if (t->helper) return wrong = "the lab's own mistake in a part of its Linux, line " + std::to_string(error.line) + ": " + error.text, -1;
        const std::string row = lineOf(text, error.line);
        return wrong = "  File \"" + m->listedAs + "\", line " + std::to_string(error.line) + "\n" + (row.empty() ? "" : "    " + row + "\n") + "SyntaxError: " + error.text, -1;
    }
    if (!again)
        for (Value& v : m->program.consts) m->keep(v);
    t->parent = how.parent, t->group = how.group ? how.group : t->pid, t->argv = how.argv, t->env = how.env, t->cwd = how.cwd, t->began = t->markAt[0] = t->markAt[1] = how.at;
    t->fd[0] = how.fed ? -1 : how.in, t->fd[1] = how.out, t->fd[2] = how.err;
    for (int k = 1; k <= 2; ++k)
        if (Stream* const s = stream(t->fd[k])) ++s->writers;
    m->start(how.at);
    m->thought = pace.boot;  // (until its first line the processor is busy with getting it started)
    if (how.fed) m->typed = how.input;
    if (Stream* const s = stream(t->fd[0])) {
        s->reader = t->pid, s->heard = true;
        m->typed.swap(s->data);
        m->typedOver = s->writers == 0;
    } else if (t->fd[0] != 0) m->typedOver = true;
    const int pid = t->pid;
    m->outlet     = [this, pid](const std::string& s, bool mistakes) {
        if (Task* const me = task(pid)) write(*me, mistakes ? 2 : 1, s);
    };
    if (own) {
        for (auto& o : tasks_)  // (the one that was looked at until now may go)
            if (o->pid == shown_ && o->over && o->own) o->own.reset(), o->m = nullptr;
        shown_ = pid;
    }
    t->own = std::move(m), t->m = t->own.get();
    tasks_.push_back(std::move(t));
    return pid;
}

void System::signal(Task& to, int number, double at, bool noWait) {
    if (to.over || !to.m || to.m->over) return;
    Machine& m = *to.m;
    if (number == 0) return;
    // A conversation over a bus is the driver's business, and that sees it through before a signal ends or interrupts the program:
    // the signal waits for it, as long as that is a matter of milliseconds.
    const auto waits = [&] {
        if (noWait || !onBus(m)) return false;
        if (to.late.empty()) to.lateBy = at + kSeenThrough;
        if (at >= to.lateBy) return false;
        to.late.push_back(number);
        return true;
    };
    if (number == 18) {  // SIGCONT: it goes on from now, and hears what was sent to it in the meantime
        if (to.stopped) {
            to.stopped = 0, to.fresh = false;
            for (auto& f : m.fibers)
                if (!f->done) f->clock = std::max(f->clock, at);
            const std::vector<int> waited = std::move(to.pending);
            to.pending.clear();
            for (const int n : waited)
                if (!to.over) signal(to, n, at);
            if (to.over || !to.m) return;
        }
        m.heard(18, at);
        return stir(at);
    }
    if (to.stopped && number != 9) return to.pending.push_back(number);  // (only SIGKILL reaches one that is stopped)
    if (number == 19 || number == 20 || number == 21 || number == 22) {  // SIGSTOP, and Ctrl+Z unless the program has said what it wants instead
        if (to.pid == 1 || (number != 19 && m.heard(number, at))) return m.stir(at);
        to.stopped = number, to.fresh = true;
        return stir(at);  // (who waits for it hears of it)
    }
    if (number == 2) {  // KeyboardInterrupt, unless the program has said what it wants instead: at once, also while it sleeps
        if (waits()) return;
        m.interrupt();
        for (auto& f : m.fibers)
            if (f->main && !f->done) f->clock = std::min(f->clock, at);
        return m.stir(at);
    }
    if (number != 9 && m.heard(number, at)) return m.stir(at);  // its own function for this signal, or none at all
    if (number == 17 || number == 23 || number == 28) return;  // (these do nothing by themselves)
    if (waits()) return;
    m.ends(at, 128 + number);
    close(to, at);  // (now, and not when its own clock says: it may have been asleep until much later)
}

// A library of Python has a pin as long as its program runs, or until it lets go of it; gpioset and gpiomon note theirs.
// edges: which changes its holder waits for (1 rising, 2 falling, 3 both), as the system's own list of the lines tells it.
int System::holder(int gpio, const Machine* but, int* edges) {
    const auto has = [gpio](const std::vector<int>& v) { return std::find(v.begin(), v.end(), gpio) != v.end(); };
    if (edges) *edges = 0;
    for (const auto& t : tasks_) {
        if (t->over || !t->m || t->m == but || t->m->over) continue;
        const Machine& m    = *t->m;
        const bool     zero = std::any_of(m.claimed.begin(), m.claimed.end(), [gpio](const auto& k) { return k.first == gpio; });
        if (!zero && !has(m.ins) && !has(m.outs)) continue;
        if (edges) {
            int           mode = 0;
            PinHost::Pull pull = PinHost::None;
            bool          high = false;
            pins_.setAs(gpio, mode, pull, high);
            for (const Watch& w : m.watches)
                if (w.gpio == gpio) *edges |= (w.rising ? 1 : 0) | (w.falling ? 2 : 0);
            if (zero && mode == 1) *edges = 3;  // (gpiozero listens at every input of its own, whether the program asks for that or not)
        }
        return t->pid;
    }
    if (const auto note = notes_.find("gpio:" + std::to_string(gpio)); note != notes_.end()) {
        const size_t tab = note->second.find('\t');
        Task* const  by  = tab == std::string::npos ? nullptr : task(std::atoi(note->second.c_str() + tab + 1));
        if (by && !by->over && by->m != but) return by->pid;
    }
    return 0;
}
void System::halt(bool again, double at) {
    down_ = true;
    for (auto& t : tasks_)
        if (!t->over && t->m != &first_) t->m->ends(at, 128 + 15);
    if (!first_.over && !tasks_.front()->over) first_.ends(at, 128 + 15);
    if (again) return pins_.origin().cause = 3, pins_.origin().when = at, pins_.reboot(at);
    bool heard = false;  // switched off: no pin puts anything out any more
    for (int g = 0; g < 64; ++g)
        if (pins_.exists(g)) heard = pins_.release(g, at) || heard;
    if (heard) first_.acted(at);
}

// ---- The terminal, pipes and files --------------------------------------------------------------------------------------------
void System::write(Task& by, int which, const std::string& text) {
    const int to = by.fd[which];
    if (to == 0) return first_.print(text);
    Stream* const s = stream(to);
    if (!s) return;
    const double at = by.m ? by.m->present() : now_;
    if (!put(to, text, at, &by)) signal(by, 13, at);  // nobody reads what it writes
}
bool System::put(int id, const std::string& text, double at, const Task* by) {
    if (id == 0) return first_.print(text), true;  // the terminal
    if (id < 0) return true;                       // nowhere
    Stream* const s = stream(id);
    if (!s) return false;
    if (!s->file.empty()) {
        if (text.empty()) return true;
        std::shared_ptr<std::string>& own = first_.disk->written[s->file];
        if (!own) own = std::make_shared<std::string>();
        if (s->unit.empty()) *own += text;
        else {  // the journal: every line with when it was said, for which service, and by whom
            std::string who = by && by->pid == 1 ? "systemd" : by && !by->argv.empty() ? by->argv[0] : "kernel";
            if (const size_t slash = who.rfind('/'); slash != std::string::npos) who.erase(0, slash + 1);
            if (!who.empty() && who[0] == '-') who.erase(0, 1);
            int               pid  = by ? by->pid : 0;
            const size_t      tab  = s->unit.find('\t');
            const std::string unit = s->unit.substr(0, tab);
            if (tab != std::string::npos) {  // (the one that writes says whose line it is: cron for its jobs, logger)
                const size_t more = s->unit.find('\t', tab + 1);
                who = s->unit.substr(tab + 1, more == std::string::npos ? more : more - tab - 1);
                if (more != std::string::npos) pid = std::atoi(s->unit.c_str() + more + 1);
            }
            s->part += text;
            for (size_t end = s->part.find('\n'); end != std::string::npos; end = s->part.find('\n')) {
                char stamp[40];
                std::snprintf(stamp, sizeof stamp, "%.6f", static_cast<double>(kNoon) + at);  // (the clock of every Raspberry Pi here)
                *own += std::string(stamp) + "\t" + unit + "\t" + who + "\t" + std::to_string(pid) + "\t" + s->part.substr(0, end) + "\n";
                s->part.erase(0, end + 1);
            }
            if (own->size() > kJournal) {  // the oldest half goes, as a real journal is kept below a size
                const size_t cut = own->find('\n', own->size() / 2);
                own->erase(0, cut == std::string::npos ? own->size() : cut + 1);
            }
        }
        first_.disk->gone.erase(s->file), ++first_.disk->changes, first_.disk->times[s->file] = at;
        return true;
    }
    if (!s->heard) return false;
    if (text.empty()) return true;
    if (Task* const r = s->reader ? task(s->reader) : nullptr; r && !r->over) r->m->typed += text, r->m->stir(at);
    else if (!s->reader) s->data += text, stir(at);
    else return false;
    return true;
}
void System::drop(int id, double at) {
    Stream* const s = stream(id);
    if (!s || --s->writers > 0) return;
    if (Task* const r = s->reader ? task(s->reader) : nullptr; r && !r->over) r->m->typedOver = true;
    if (!s->heard) streams_.erase(id);
    stir(at);  // (whoever reads it has come to its end)
}
int System::pipe() {
    streams_[next_] = Stream();
    return next_++;
}
int System::file(const std::string& name, const std::string& unit) {
    streams_[next_].file = name, streams_[next_].unit = unit;
    return next_++;
}
void System::shut(int id) {
    Stream* const s = stream(id);
    if (!s) return;
    if (s->writers > 0) s->heard = false, s->data.clear();  // (it goes when the last one that writes into it has)
    else streams_.erase(id);
}

bool System::feed(Machine& m) {
    Task* const t = of(m);
    if (!t || t->fd[0] != 0 || t->group != fore_) return false;
    if (held_.empty() || (&m != &first_ && m.typed.find('\n') != std::string::npos)) return true;
    if (held_[0] == kEnd) return held_.erase(0, 1), m.typedEnd = true;  // Ctrl+D: for whoever reads now this is the end, once
    // (The program that the computer starts with has always been given all of it at once.)
    const size_t end = &m == &first_ ? std::string::npos : held_.find('\n'), stop = held_.find(kEnd);
    const size_t n   = std::min(end == std::string::npos ? held_.size() : end + 1, stop == std::string::npos ? held_.size() : stop);
    m.typed += held_.substr(0, n), held_.erase(0, n);
    return true;
}
void System::echo(const std::string& text) { first_.print(text); }
void System::fore(int group, double at) {
    fore_ = group;
    for (auto& t : tasks_)
        if (!t->over && t->group == fore_) t->m->stir(at);
}

void System::type(const std::string& text) {
    const bool read = std::any_of(tasks_.begin(), tasks_.end(), [this](const std::unique_ptr<Task>& t) { return !t->over && !t->m->over && t->group == fore_ && t->fd[0] == 0; });
    if (!read && text.size() == 1 && text[0] == kEnd) return;  // (an end for nobody)
    held_ += text;
    if (!read && !down_ && !shell_) login(now_);  // nobody is there for it: a shell begins
    for (auto& t : tasks_)
        if (!t->over && t->group == fore_) t->m->stir(now_);
}
void System::login(double t) {
    Start s;
    s.argv = {"-bash"}, s.code = "import _bash\n_bash.main()\n", s.parent = 1102, s.pid = task(kLogin) ? 0 : kLogin, s.at = t;
    std::string wrong;
    shell_ = spawn(s, wrong);
    if (shell_ < 0) first_.print("(" + wrong + ")\n"), shell_ = 0;
    else fore_ = shell_;
}
void System::boot(double t) {
    // Its first program (PID 1) is there only if there is something that a system does by itself when it starts: a service
    // that was enabled, /etc/rc.local, a table of cron. Without any of these the computer is exactly what it was without Linux.
    const auto work = [](const std::string& n) {
        return n == "/etc/rc.local" || n.rfind("/etc/systemd/system/multi-user.target.wants/", 0) == 0 || n.rfind("/var/spool/cron/crontabs/", 0) == 0;
    };
    // What lies in the memory of a real one is gone when it starts: /tmp, /run, /dev/shm.
    const auto brief = [](const std::string& n) { return n.rfind("/tmp/", 0) == 0 || n.rfind("/run/", 0) == 0 || n.rfind("/dev/shm/", 0) == 0; };
    Disk& d = *first_.disk;
    for (auto k = d.written.begin(); k != d.written.end();) k = brief(k->first) ? (++d.changes, d.written.erase(k)) : std::next(k);
    for (auto k = d.folders.begin(); k != d.folders.end();) k = brief(*k) ? d.folders.erase(k) : std::next(k);
    for (auto k = d.modes.begin(); k != d.modes.end();) k = brief(k->first) ? d.modes.erase(k) : std::next(k);
    for (auto k = d.times.begin(); k != d.times.end();) k = brief(k->first) ? d.times.erase(k) : std::next(k);
    bool any = false;
    for (const auto& f : first_.files.all()) any = any || (work(f.first) && !first_.disk->gone.count(f.first));
    for (const auto& f : first_.disk->written) any = any || work(f.first);
    if (any) {
        Start s;
        s.argv = {"/sbin/init"}, s.code = "import _init\n_init.main()\n", s.pid = 1, s.root = true, s.at = t, s.cwd = "/", s.in = s.out = -1;
        std::string wrong;
        if (spawn(s, wrong) < 0) first_.print("(" + wrong + ")\n");
    }
    if (!starts_) login(t);
}
void System::at(double now) {
    now_ = now;
    // For top: what each program had had of the processor about a second ago.
    for (auto& t : tasks_) {
        if (t->over || now - t->markAt[1] < 1.0) continue;
        t->markAt[0] = t->markAt[1], t->markOf[0] = t->markOf[1];
        t->markAt[1] = now, t->markOf[1] = t->m->thought;
    }
    // The load: how many programs computed at once. As the kernel does, the system looks every five seconds, and lets what was before fade.
    while (now - loadAt_ >= 5.0) {
        static const double kFades[3] = {1884.0 / 2048.0, 2014.0 / 2048.0, 2037.0 / 2048.0};  // (the kernel's own numbers for a minute, five and fifteen)
        const double sum = allWork(), many = std::max(0.0, sum - loadSum_) / 5.0;
        for (int k = 0; k < 3; ++k) load_[k] = load_[k] * kFades[k] + many * (1.0 - kFades[k]);
        loadSum_ = sum, loadAt_ += 5.0;
    }
    if (lateStop_ && (!onBus(first_) || now >= lateStopBy_)) {
        lateStop_ = false;
        if (single()) first_.interrupt();
        else interrupt();
    }
}
void System::interrupt() {
    if (single()) {
        // (A conversation over a bus is seen through first, as for the signals of programs that a shell has started.)
        if (!lateStop_ && !first_.over && onBus(first_)) lateStop_ = true, lateStopBy_ = now_ + kSeenThrough;
        if (lateStop_) return;
        return first_.interrupt();
    }
    bool any = false;
    for (auto& t : tasks_) any = any || (!t->over && t->group == fore_);
    if (!any) return;
    first_.print("^C");  // (as a terminal shows the key. The shell begins a new line if what ran has died of it; a program that catches it goes on in this line.)
    for (auto& t : tasks_)
        if (!t->over && t->group == fore_) signal(*t, 2, now_);
}
void System::window(int charsAcross, int linesDown) {
    charsAcross = std::clamp(charsAcross, 20, 500), linesDown = std::clamp(linesDown, 4, 200);
    if (charsAcross == screenWide_ && linesDown == screenHigh_) return;
    screenWide_ = charsAcross, screenHigh_ = linesDown;
    for (auto& t : tasks_)  // SIGWINCH: it does nothing unless a program has asked to hear of it
        if (!t->over && t->group == fore_) signal(*t, 28, now_);
}
void System::suspend() {
    if (single()) return;  // (the program that the computer starts with has no shell that would take the terminal back)
    bool any = false;
    for (auto& t : tasks_)
        if (!t->over && t->group == fore_) {
            const bool ran = t->stopped == 0;
            signal(*t, 20, now_);
            any = any || (ran && t->stopped != 0);
        }
    if (any) first_.print("^Z");  // (as a terminal shows the key. A program that takes the key itself, as the shell does, shows what it likes.)
}

// ---- The module _linux --------------------------------------------------------------------------------------------------------
namespace {

Did needs(Call& c, const std::string& what) { return c.raise("TypeError", what); }
System* systemOf(Call& c) {
    if (!c.m.system) c.raise("OSError", "this computer has no Linux");
    return c.m.system;
}
bool textsIn(Call& c, const Value& v, std::vector<std::string>& out) {
    std::vector<Value> all;
    if (!c.m.iterate(v, all)) return false;
    for (const Value& x : all) {
        if (!x.is(Sort::Str)) return needs(c, "a list of texts is needed"), false;
        out.push_back(static_cast<Str*>(x.o)->s);
    }
    return true;
}
Value texts(Call& c, const std::vector<std::string>& all) {
    std::vector<Value> v;
    for (const std::string& s : all) v.push_back(c.m.str(s));
    return c.m.list(std::move(v));
}
int streamIn(Call& c, int k, int otherwise) {  // None: as its own; a number: that stream (-1: nowhere)
    return c.n > k && c.pos[k].whole() ? static_cast<int>(c.pos[k].i) : otherwise;
}

// spawn(argv, code, stdin, stdout, stderr, cwd, env, group, parent, pid, root): its number, or (what it would have ended with, why it cannot begin)
Did lSpawn(Call& c) {
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Task* const me = os->of(c.m);
    if (!me) return c.raise("OSError", "this program is not known to its system");
    System::Start s;
    if (c.n < 1 || !textsIn(c, c.pos[0], s.argv) || s.argv.empty()) return c.n < 1 || s.argv.empty() ? needs(c, "spawn() needs what to run") : Did::Raise;
    if (c.n > 1 && c.pos[1].is(Sort::Str)) s.code = static_cast<Str*>(c.pos[1].o)->s;
    if (c.n > 2 && c.pos[2].is(Sort::Str)) s.fed = true, s.input = static_cast<Str*>(c.pos[2].o)->s;
    s.in  = streamIn(c, 2, me->fd[0]), s.out = streamIn(c, 3, me->fd[1]), s.err = streamIn(c, 4, me->fd[2]);
    s.cwd = c.n > 5 && c.pos[5].is(Sort::Str) ? plainPath(c.m, static_cast<Str*>(c.pos[5].o)->s) : c.m.where;
    s.env = me->env;
    if (c.n > 6 && !c.pos[6].isNone()) {
        std::vector<std::string> all;
        if (!textsIn(c, c.pos[6], all)) return Did::Raise;
        s.env.clear();
        for (const std::string& kv : all)
            if (const size_t eq = kv.find('='); eq != std::string::npos) s.env[kv.substr(0, eq)] = kv.substr(eq + 1);
    }
    s.group  = static_cast<int>(c.whole(7, nullptr, 0));
    s.parent = c.n > 8 && c.pos[8].whole() ? static_cast<int>(c.pos[8].i) : me->pid;
    s.pid    = static_cast<int>(c.whole(9, nullptr, 0));
    s.root   = c.yes(10, nullptr, me->root), s.keptBack = c.m.keptBack;
    if (s.pid && os->task(s.pid)) return c.give(c.m.list({Value::of(1), c.m.str("it runs already")}, Sort::Tuple));
    s.at = c.f.clock;
    std::string wrong;
    const int   pid = os->spawn(s, wrong);
    if (pid < 0) return c.give(c.m.list({Value::of(pid == -2 ? 2 : 1), c.m.str(wrong), Value::of(os->lost())}, Sort::Tuple));  // (what it ends with, why, its number)
    return c.give(Value::of(pid));
}
Did lNumber(Call& c) {  // number(): the number of a program that cannot even begin (a service whose file is not there): the system has split it off all the same
    System* const os = systemOf(c);
    return os ? c.give(Value::of(os->number())) : Did::Raise;
}
// wait(pid, block = True): what it has ended with; None: it still runs. wait(-1, ...): (which child, what with), or None.
Did lWait(Call& c) {
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    const int  pid   = static_cast<int>(c.whole(0, nullptr, -1));
    const bool block = c.yes(1, nullptr, true), stops = c.yes(2, nullptr, false);
    if (pid < 0) {
        bool any = false;
        for (const auto& t : os->tasks()) {
            if (t->parent != c.m.pid || t->asked) continue;
            any = true;
            if (stops && !t->over && t->stopped && t->fresh) return t->fresh = false, c.give(c.m.list({Value::of(t->pid), Value::of(-t->stopped)}, Sort::Tuple));
            if (!t->over) continue;
            t->asked = true;
            return c.give(c.m.list({Value::of(t->pid), Value::of(t->status)}, Sort::Tuple));
        }
        if (!any || !block) return c.nothing();
        return os->park(c.f), Did::Again;
    }
    System::Task* const t = os->task(pid);
    if (!t) return c.raise("ChildProcessError", "[Errno 10] No child processes");
    if (t->over) return t->asked = true, c.give(Value::of(t->status));
    if (stops && t->stopped && t->fresh) return t->fresh = false, c.give(Value::of(-t->stopped));  // (it has not ended: it was stopped)
    if (!block) return c.nothing();
    return os->park(c.f), Did::Again;
}
Did lGroup(Call& c) {  // group(pid): the group that it belongs to; group(pid, g): from now on this one (0: one of its own). None: there is none with this number
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Task* const t = os->task(static_cast<int>(c.whole(0, nullptr, -1)));
    if (!t || t->over) return c.nothing();
    if (c.n > 1) {
        const int g = static_cast<int>(c.whole(1, nullptr, 0));
        t->group  = g > 0 ? g : t->pid;
    }
    return c.give(Value::of(t->group));
}
Did lStopped(Call& c) {  // stopped(pid): the signal that has stopped it; 0: it runs, or there is none with this number
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    const System::Task* const t = os->task(static_cast<int>(c.whole(0, nullptr, -1)));
    return c.give(Value::of(t && !t->over ? t->stopped : 0));
}
Did lKill(Call& c) {  // kill(pid, signal): False: there is none with this number
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    const int pid = static_cast<int>(c.whole(0, nullptr, 0)), n = static_cast<int>(c.whole(1, nullptr, 15));
    if (c.f.stage == 1) {  // it has stopped itself, and is here again whenever something stirs: on only when somebody has let it
        if (const System::Task* const me = os->of(c.m); me && me->stopped) return os->park(c.f), Did::Again;
        return c.f.stage = 0, c.give(Value::of(true));
    }
    bool      any = false, own = false;
    for (const auto& t : os->tasks()) {
        if (t->over || (pid > 0 ? t->pid != pid : t->group != -pid)) continue;  // (below 0: all of a group)
        any = true;
        if (t->m == &c.m) {  // itself
            if (n >= 18 && n <= 22) os->signal(*t, n, c.f.clock);  // (to stop and to go on are the system's own business)
            else if (n == 2) {  // KeyboardInterrupt: at once if its main thread asks for it, unless the program has said what it wants instead
                if (!c.f.main) c.m.interrupt();
                else own = !c.m.heard(2, c.f.clock);
            } else if (n == 9 || !c.m.heard(n, c.f.clock)) {
                if (n != 17 && n != 18 && n != 23 && n != 28 && n != 0) c.m.ends(c.f.clock, 128 + n);
            }
        } else os->signal(*t, n, c.f.clock);
    }
    if (own) return c.raise("KeyboardInterrupt", "");
    if (const System::Task* const me = os->of(c.m); me && me->stopped) return c.f.stage = 1, os->park(c.f), Did::Again;  // (it has stopped itself)
    return c.give(Value::of(any));
}
Did lPipe(Call& c) {
    System* const os = systemOf(c);
    return os ? c.give(Value::of(os->pipe())) : Did::Raise;
}
Did lFile(Call& c) {  // file(name): a stream that adds to this file; file(name, unit): the file is the journal, and what comes is this service's
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    if (c.n < 1 || !c.pos[0].is(Sort::Str)) return needs(c, "file() needs a name");
    return c.give(Value::of(os->file(plainPath(c.m, static_cast<Str*>(c.pos[0].o)->s), c.n > 1 && c.pos[1].is(Sort::Str) ? static_cast<Str*>(c.pos[1].o)->s : std::string())));
}
Did lRead(Call& c) {  // read(stream, block = True): what has come; "": it is at its end; None: nothing yet
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Stream* const s = os->stream(static_cast<int>(c.whole(0, nullptr, -1)));
    if (!s) return c.give(c.m.str(""));
    if (!s->data.empty()) {
        std::string all;
        all.swap(s->data);
        return c.give(c.m.str(std::move(all)));
    }
    if (s->writers <= 0) return c.give(c.m.str(""));
    if (!c.yes(1, nullptr, true)) return c.nothing();
    return os->park(c.f), Did::Again;
}
Did lWrite(Call& c) {  // write(stream, text): False: nobody takes it. Stream 0 is the terminal, -1 is nowhere.
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    if (c.n < 2 || !c.pos[1].is(Sort::Str)) return needs(c, "write() needs a stream and a text");
    return c.give(Value::of(os->put(static_cast<int>(c.whole(0, nullptr, -1)), static_cast<Str*>(c.pos[1].o)->s, c.f.clock, os->of(c.m))));
}
Did lHold(Call& c) {  // hold(stream): this program is going to write into it, and says with drop() when it has done
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    if (System::Stream* const s = os->stream(static_cast<int>(c.whole(0, nullptr, -1)))) ++s->writers;
    return c.nothing();
}
Did lDrop(Call& c) {
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    os->drop(static_cast<int>(c.whole(0, nullptr, -1)), c.f.clock);
    return c.nothing();
}
Did lShut(Call& c) {
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    os->shut(static_cast<int>(c.whole(0, nullptr, -1)));
    return c.nothing();
}
Did lFore(Call& c) {  // fore(): the group that the terminal belongs to; fore(group): from now on
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    if (c.n > 0 && c.pos[0].whole()) os->fore(static_cast<int>(c.pos[0].i), c.f.clock);
    return c.give(Value::of(os->fore()));
}
Did lTasks(Call& c) {  // those that run: (number, parent, group, what it was started with, since when, a part of the system?, where its input comes from)
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    std::vector<Value> all;
    for (const auto& t : os->tasks())
        if (!t->over && !t->m->over)
            all.push_back(c.m.list({Value::of(t->pid), Value::of(t->parent), Value::of(t->group), texts(c, t->argv), Value::of(t->began), Value::of(t->helper), Value::of(t->fd[0])}, Sort::Tuple));
    return c.give(c.m.list(std::move(all)));
}
// all that run, as ps shows them: (number, parent, root?, a program of the lab's?, what it was started with, since when, its input, busy?, group, a part of the system?, stopped?,
// s of the processor's time, its share of a core, its threads)
Did lSeen(Call& c) {
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    std::vector<Value> all;
    for (const System::Seen& s : os->seen())
        all.push_back(c.m.list({Value::of(s.pid), Value::of(s.parent), Value::of(s.root), Value::of(s.real), texts(c, s.argv), Value::of(s.began), Value::of(s.input), Value::of(s.busy), Value::of(s.group),
                                Value::of(s.helper), Value::of(s.stopped), Value::of(s.thought), Value::of(s.share), Value::of(s.threads)}, Sort::Tuple));
    return c.give(c.m.list(std::move(all)));
}
Did lMe(Call& c) {  // (number, parent, group, its environment as "NAME=value", (where its input comes from, and where its two outputs go), root?)
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Task* const me = os->of(c.m);
    if (!me) return c.nothing();
    std::vector<std::string> env;
    for (const auto& [k, v] : me->env) env.push_back(k + "=" + v);
    const Value fds = c.m.list({Value::of(me->fd[0]), Value::of(me->fd[1]), Value::of(me->fd[2])}, Sort::Tuple);
    return c.give(c.m.list({Value::of(me->pid), Value::of(me->parent), Value::of(me->group), texts(c, env), fds, Value::of(me->root)}, Sort::Tuple));
}
Did lSetEnv(Call& c) {  // env(name, value): for itself and those that it starts; value None: no longer
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Task* const me = os->of(c.m);
    if (!me || c.n < 1 || !c.pos[0].is(Sort::Str)) return c.nothing();
    const std::string& k = static_cast<Str*>(c.pos[0].o)->s;
    if (c.n > 1 && c.pos[1].is(Sort::Str)) me->env[k] = static_cast<Str*>(c.pos[1].o)->s;
    else me->env.erase(k);
    return c.nothing();
}
Did lRoot(Call& c) {  // root(): does the system take this program for root? root(on): from now on, or no longer; what it was before
    if (!systemOf(c)) return Did::Raise;
    const bool was = c.m.asRoot;
    if (c.n > 0 && !c.pos[0].isNone()) c.m.asRoot = c.yes(0, nullptr, false);
    return c.give(Value::of(was));
}
// costs(seconds): so long this has taken. Most commands run inside the shell that was asked for them, but on a real system each is a program
// of its own: so what the processor does for one is not counted as the shell's own work, but as that of a program which it started and which has ended.
Did lCosts(Call& c) {
    const double took = std::max(0.0, c.num(0, nullptr, 0.0));
    if (c.f.workFrom >= 0.0) c.f.worked += std::max(0.0, c.f.clock - c.f.workFrom);
    c.f.clock += took;
    if (c.f.workFrom >= 0.0) c.f.workFrom = c.f.clock;
    if (c.m.system) c.m.system->did(c.m, took);
    return c.nothing();
}
// spent(): (s of the processor's time that this program has had, s that those had had which it started and which have ended);
// spent(pid): the same of that one, or None if the system knows of none.
Did lSpent(Call& c) {
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Task* const t = c.n > 0 && !c.pos[0].isNone() ? os->task(static_cast<int>(c.whole(0, nullptr, 0))) : os->of(c.m);
    if (!t) return c.nothing();
    // (Its own counts up to this moment: what it has computed in its present turn is not in the sum yet.)
    const double own = t->m == &c.m ? c.m.thought + c.f.worked + (c.f.workFrom < 0.0 ? 0.0 : std::max(0.0, c.f.clock - c.f.workFrom)) : os->timeOf(*t);
    return c.give(c.m.list({Value::of(own), Value::of(t->kin)}, Sort::Tuple));
}
Did lNote(Call& c) {  // note(name): what the system has noted under it, or None; note(name, text): notes it ("": no longer)
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    if (c.n < 1 || !c.pos[0].is(Sort::Str)) return needs(c, "note() needs a name");
    const std::string& k = static_cast<Str*>(c.pos[0].o)->s;
    if (c.n > 1 && c.pos[1].is(Sort::Str)) {
        const std::string& v = static_cast<Str*>(c.pos[1].o)->s;
        if (v.empty()) os->notes().erase(k);
        else os->notes()[k] = v;
        return c.nothing();
    }
    const auto at = os->notes().find(k);
    return at == os->notes().end() ? c.nothing() : c.give(c.m.str(at->second));
}
Did lNotes(Call& c) {  // notes(beginning): the names that begin so
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    const std::string front = c.n > 0 && c.pos[0].is(Sort::Str) ? static_cast<Str*>(c.pos[0].o)->s : "";
    std::vector<std::string> all;
    for (const auto& [k, v] : os->notes())
        if (k.compare(0, front.size(), front) == 0) all.push_back(k);
    return c.give(texts(c, all));
}
Did lPost(Call& c) {  // post(pid, text): False: nobody has this number
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Task* const t = os->task(static_cast<int>(c.whole(0, nullptr, 0)));
    if (!t || t->over || c.n < 2 || !c.pos[1].is(Sort::Str)) return c.give(Value::of(false));
    t->mail.push_back(static_cast<Str*>(c.pos[1].o)->s);
    t->m->stir(c.f.clock);
    return c.give(Value::of(true));
}
Did lMail(Call& c) {  // mail(most = None): the next thing that was sent to it; None: nothing has come within so many seconds
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    System::Task* const me = os->of(c.m);
    if (!me) return c.nothing();
    if (!me->mail.empty()) {
        const std::string s = me->mail.front();
        me->mail.pop_front();
        c.f.stage = 0;
        return c.give(c.m.str(s));
    }
    if (c.n > 0 && !c.pos[0].isNone()) {
        if (parks(c.f, c.num(0, nullptr, 0.0))) return c.f.stage = 0, c.nothing();
        return Did::Again;
    }
    return os->park(c.f), Did::Again;
}
Did lHalt(Call& c) {  // halt(again): the system ends, and with 'again' the computer starts anew
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    os->halt(c.yes(0, nullptr, false), c.f.clock);
    c.m.acted(c.f.clock);
    return c.nothing();
}
Did lNow(Call& c) { return c.give(Value::of(c.f.clock)); }  // s of the circuit's time
// doors(): the ends of conversations over the network that the programs hold, if they have a port here:
// (number of the program, what it was started as, its address, port, a stream?, can it be called?, the other side's address, and port)
Did lDoors(Call& c) {
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    Air* const         air = c.m.pins.air();
    std::vector<Value> all;
    for (const auto& t : os->tasks()) {
        if (!air || t->over || !t->m) continue;
        for (int k : t->m->sockets) {
            if (!air->isOpen(k) || air->here(k).port == 0) continue;
            const Door here = air->here(k), there = air->there(k);
            all.push_back(c.m.list({Value::of(t->pid), c.m.str(t->argv.empty() ? std::string() : t->argv[0]), c.m.str(addressText(here.at)), Value::of(here.port), Value::of(air->streams(k)),
                                    Value::of(air->listens(k)), c.m.str(addressText(there.at)), Value::of(there.port)}, Sort::Tuple));
        }
    }
    return c.give(c.m.list(std::move(all)));
}
Did lWindow(Call& c) {  // window(): (columns, lines) that the terminal shows
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    return c.give(c.m.list({Value::of(os->screenWide()), Value::of(os->screenHigh())}, Sort::Tuple));
}
Did lHolder(Call& c) {  // holder(gpio): another program has this pin: (its number, the changes that it waits for: 1 rising, 2 falling, 3 both), or None
    System* const os = systemOf(c);
    if (!os) return Did::Raise;
    int       edges = 0;
    const int by    = os->holder(static_cast<int>(c.whole(0, nullptr, -1)), &c.m, &edges);
    return by ? c.give(c.m.list({Value::of(by), Value::of(edges)}, Sort::Tuple)) : c.nothing();
}
Did lBooks(Call& c) {  // books(): the libraries for parts that the lab's Python has on a Raspberry Pi, by the names that a program imports
    return c.give(texts(c, librariesFor(Language::Python)));
}
Did lUp(Call& c) {  // up(): s that the system has been on; up(True): s that it had been on when its programs could begin
    System* const os = systemOf(c);
    return os ? c.give(Value::of(c.yes(0, nullptr, false) ? os->had() : os->up(c.f.clock))) : Did::Raise;
}
// pin(gpio): (what it is set to, its pull, what it drives, what is seen at it), or None: the board has no such pin, or cannot tell.
// pin(gpio, 1, pull): an input (pull: 0 none, 1 up, 2 down); pin(gpio, 2, high): an output; pin(gpio, 0): nothing drives it any more.
Did lPin(Call& c) {
    const int g    = static_cast<int>(c.whole(0, nullptr, -1));
    PinHost&  pins = c.m.pins;
    if (g < 0 || g > 63 || !pins.exists(g)) return c.nothing();
    if (c.n > 1) {
        const int  what = static_cast<int>(c.whole(1, nullptr, 0)), how = static_cast<int>(c.whole(2, nullptr, 0));
        const bool did  = what == 2   ? pins.output(g, how != 0, c.f.clock)
                          : what == 1 ? pins.input(g, how == 1 ? PinHost::Up : how == 2 ? PinHost::Down : PinHost::None, c.f.clock)
                                      : pins.release(g, c.f.clock);
        if (did) c.m.acted(c.f.clock);
        c.f.clock += c.m.pace.pin;
        return c.nothing();
    }
    if (pins.seen() < c.f.clock) return Did::Again;
    int           mode = 0;
    PinHost::Pull pull = PinHost::None;
    bool          high = false;
    if (!pins.setAs(g, mode, pull, high)) return c.nothing();
    return c.give(c.m.list({Value::of(mode), Value::of(static_cast<int>(pull)), Value::of(high), Value::of(pins.level(g, c.f.clock))}, Sort::Tuple));
}

const std::vector<Entry> kLinux = {{"spawn", lSpawn, 0, 0}, {"wait", lWait, 0, 0}, {"stopped", lStopped, 0, 0}, {"group", lGroup, 0, 0}, {"kill", lKill, 0, 0}, {"pipe", lPipe, 0, 0}, {"file", lFile, 0, 0}, {"read", lRead, 0, 0},
                                   {"write", lWrite, 0, 0}, {"hold", lHold, 0, 0}, {"drop", lDrop, 0, 0}, {"shut", lShut, 0, 0}, {"fore", lFore, 0, 0}, {"tasks", lTasks, 0, 0}, {"seen", lSeen, 0, 0}, {"me", lMe, 0, 0}, {"env", lSetEnv, 0, 0},
                                   {"root", lRoot, 0, 0}, {"costs", lCosts, 0, 0}, {"note", lNote, 0, 0}, {"notes", lNotes, 0, 0}, {"post", lPost, 0, 0}, {"mail", lMail, 0, 0}, {"halt", lHalt, 0, 0},
                                   {"now", lNow, 0, 0}, {"up", lUp, 0, 0}, {"spent", lSpent, 0, 0}, {"number", lNumber, 0, 0}, {"books", lBooks, 0, 0}, {"doors", lDoors, 0, 0}, {"pin", lPin, 0, 0}, {"holder", lHolder, 0, 0}, {"window", lWindow, 0, 0}};

// ---- The runner of a Raspberry Pi: its first program, and the system around it
class Pi : public Script {
public:
    Pi(PinHost& pins, const Pace& pace) : Script(pins, pace, Language::Python), os_(m, pins, pace), starts_(!pace.prompt) {}
    void start(double t) override {
        os_.begin(t, starts_);
        if (starts_) m.start(t);
        os_.boot(t);
    }
    double run(double until) override {
        os_.at(until);
        if (os_.single()) return Script::run(until);
        return os_.run(until);
    }
    double clock() const override { return os_.single() ? Script::clock() : os_.clock(); }
    void   begins(double budget) override { Script::begins(budget), os_.begins(kShare * budget); }
    bool   behind() const override { return os_.single() ? Script::behind() : os_.busy(); }
    bool   halts() const override { return behind(); }
    void   stir(double at) override { os_.stir(at); }
    void   interrupt() override { os_.interrupt(); }
    void   type(const std::string& text) override { os_.type(text); }
    void   end() override { os_.type(std::string(1, kEnd)); }
    void   suspend() override { os_.suspend(); }
    void   window(int charsAcross, int linesDown) override { os_.window(charsAcross, linesDown); }
    bool   ended() const override { return os_.over(); }
    const Machine& shown() const override { return os_.shown(); }

private:
    System os_;
    bool   starts_;
};

}  // namespace

const std::vector<Entry>& linuxEntries() { return kLinux; }
std::unique_ptr<Script>   makePi(PinHost& pins, const Pace& pace) { return std::make_unique<Pi>(pins, pace); }

}  // namespace ckt
