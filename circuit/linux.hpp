// =============================================================================
//  circuit/linux.hpp  -  what a Raspberry Pi has around its programs
// =============================================================================
//  A Raspberry Pi runs Linux: several programs at once, a terminal that one of them
//  reads from, pipes between them, signals, and somebody who starts them when the
//  computer does. None of that is a real kernel here. Each program is a machine of
//  its own (machine.hpp) with the same pins and the same files, and with its own
//  clock; whichever is furthest behind goes on first, so that what they do to the
//  pins stays in the order in which it happens. The shell and its commands are
//  programs in the lab's Python (books_linux.cpp); what only the system can do for
//  them they ask of the module _linux, which is at the end of linux.cpp.
//
//  As long as a Raspberry Pi has only the program that it starts with, nothing of
//  this does anything: that program runs as it does on every other board.
// =============================================================================
#pragma once

#include "machine.hpp"

#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ckt {

class System {
public:
    // One program that runs. Its standard input and its two outputs lead to the terminal (0), nowhere (-1) or into a stream.
    struct Task {
        int                                pid = 0, parent = 0, group = 0;
        std::vector<std::string>           argv;
        std::unique_ptr<Machine>           own;        // its machine; the first program's belongs to the runner
        Machine*                           m = nullptr;
        int                                fd[3] = {0, 0, 0};
        double                             began = 0.0, ended = -1.0;  // s
        int                                status = 0;  // what it has ended with: 0 is well, 128 + n a signal
        bool                               over = false;
        bool                               helper = false;  // a part of the system itself, in the lab's Python: the shell, one of its commands
        bool                               asked = false;   // somebody has fetched its status
        bool                               root = false;    // it was started with sudo
        int                                stopped = 0;     // the signal that has stopped it (SIGSTOP, Ctrl+Z); 0: it runs
        bool                               fresh = false;   // it was stopped, and who waits for it has not heard of that yet
        std::vector<int>                   pending;         // signals that wait until it goes on
        std::vector<int>                   late;            // signals that wait until its conversation over a bus is over,
        double                             lateBy = 0.0;    // and no longer than until then (s)
        std::deque<std::string>            mail;       // what others have sent it
        std::map<std::string, std::string> env;
        std::string                        cwd;        // as Machine::where, when it began
        std::string                        code;       // a helper's own text
        double                             thought = 0.0;   // s of the processor's time that it had had when it ended (while it runs: Machine::thought),
        double                             kin = 0.0;       // and that those had had which it started and which have ended
        // Two moments about a second apart, and how much it had had by then: its share of the processor, as top shows it, counts from the older one.
        double                             markAt[2] = {0.0, 0.0}, markOf[2] = {0.0, 0.0};
    };
    // A pipe, or a file that something is written to.
    struct Stream {
        std::string data;         // what nobody has read yet
        int         writers = 0;  // so many programs write into it; when none does any more it has come to its end
        int         reader  = 0;  // the program whose standard input it is; 0: somebody asks for what comes
        bool        heard   = true;  // somebody still reads it: who writes where nobody does is ended (SIGPIPE)
        std::string file;         // the file that it is, by its plain name
        std::string unit;         // the file is the journal: every line is noted with its time, this service, and who said it
        std::string part;         // the beginning of a line for the journal that is not at its end yet
    };
    // How a program is to begin.
    struct Start {
        std::vector<std::string>           argv;
        std::string                        code;       // the lab's Python, for a part of the system; empty: what python3 is given in argv
        int                                in = 0, out = 0, err = 0;   // as Task::fd
        bool                               fed = false;  // its standard input is 'input', and then at its end
        std::string                        input;
        std::string                        cwd;
        std::map<std::string, std::string> env;
        int                                group = 0;  // 0: one of its own
        int                                parent = 0;
        int                                pid = 0;    // 0: the next one
        double                             at = 0.0;   // s
        bool                               root = false;
        int                                keptBack = 022;  // as Machine::keptBack: it has this from the one that starts it
    };
    // One of those that run, as ps shows it: a program, or one of the few parts of a real system that stand for what the lab does itself.
    struct Seen {
        int                      pid = 0, parent = 0, group = 0;
        bool                     root = false, real = false, busy = false, helper = false, stopped = false;  // real: a program here; busy: it computes
        std::vector<std::string> argv;
        double                   began = 0.0;  // s of the circuit's time; below 0: before it
        int                      input = 0;    // 0: the terminal is its
        double                   thought = 0.0, share = 0.0;  // s of the processor's time that it has had, and its share in the last second or two (1: a whole core)
        int                      threads = 1;  // so many of them it has
    };

    System(Machine& first, PinHost& pins, const Pace& pace);
    ~System();
    System(const System&) = delete;
    System& operator=(const System&) = delete;

    // ---- For the runner
    void   begin(double t, bool starts);    // the computer starts; starts: its own program begins with it
    bool   single() const;                  // there is the first program and nothing else
    double run(double until);
    double clock() const;
    bool   busy() const;                    // one of them has something worked out
    bool   over() const;                    // nothing runs, and nothing waits at a prompt
    void   begins(double patience);
    void   stir(double at);
    void   type(const std::string& text);
    void   boot(double t);                  // what a system does by itself when it starts: services, and the prompt
    void   interrupt();                     // Ctrl+C
    void   suspend();                       // Ctrl+Z
    void   window(int charsAcross, int linesDown);  // how much the terminal shows; what runs at the keys hears of a change (SIGWINCH)
    std::shared_ptr<Buses> boardBuses;      // what is known of the wires to chips: all the computer's programs share it (buses.cpp)
    int    screenWide() const { return screenWide_; }
    int    screenHigh() const { return screenHigh_; }
    const Machine& shown() const;           // the one whose lines and variables are looked at

    // ---- For the programs
    Task*  task(int pid);
    Task*  of(const Machine& m) { return task(m.pid); }
    int    spawn(const Start& how, std::string& wrong);  // its number; -1: it cannot begin, and wrong says why
    int    lost() const { return lost_; }   // the number that the last program which could not begin had been given; 0: none
    int    number() { return next_++; }     // the next number, for a program that never gets as far as being one
    void   write(Task& by, int which, const std::string& text);  // which: 1 its output, 2 that for mistakes
    bool   put(int stream, const std::string& text, double at, const Task* by = nullptr);  // false: nobody takes it
    void   drop(int stream, double at);     // one that wrote into it does so no longer
    bool   feed(Machine& m);                // gives it the next typed line if the terminal is its; false: it is not
    void   echo(const std::string& text);   // the terminal shows what was typed
    void   at(double now);                  // so far the circuit has got
    void   signal(Task& to, int number, double at, bool noWait = false);
    void   close(Task& t, double at);       // it has ended: its streams, and those who wait for it
    int    pipe();
    int    file(const std::string& name, const std::string& unit = std::string());
    Stream* stream(int id);
    void   shut(int id);
    int    fore() const { return fore_; }
    void   fore(int group, double at);
    const std::vector<std::unique_ptr<Task>>& tasks() const { return tasks_; }
    std::vector<Seen> seen() const;  // by their numbers
    std::map<std::string, std::string>& notes() { return notes_; }
    void   halt(bool again, double at);
    int    holder(int gpio, const Machine* but, int* edges = nullptr);  // the program that has taken this pin (but: not this one): its number, or 0
    void   park(Fiber& f);                  // it waits until somebody stirs
    double now() const { return now_; }     // how far the circuit has got, about
    double up(double t) const { return had_ + std::max(0.0, t - since_); }  // s that the system has been on
    double had() const { return had_; }     // s that it had been on when its programs could begin
    double timeOf(const Task& t) const { return t.over || !t.m ? t.thought : t.m->thought; }  // s of the processor's time that it has had
    double allWork() const;                 // s of the processor's time that all its programs together have had
    void   did(const Machine& m, double s); // a command that runs inside this program has taken so long: on a real system it would have been a program of its own
    double load(int which) const { return load_[which]; }  // how many programs computed at once, on average: in the last minute (0), five (1), fifteen (2)

private:
    void   reap();
    void   login(double t);                 // a shell begins at the terminal
    Machine&                           first_;
    PinHost&                           pins_;
    Pace                               pace_;
    std::vector<std::unique_ptr<Task>> tasks_;
    std::map<int, Stream>              streams_;
    std::map<std::string, std::string> notes_;   // what the parts of the system tell each other: which services run, and the like
    std::string                        held_;    // typed, and not read by anybody yet
    // Machines of helpers that have ended, by their text: the next helper of the same kind need not be translated again.
    std::vector<std::pair<std::string, std::unique_ptr<Machine>>> spare_;
    int                                fore_ = 0;   // the group that the terminal belongs to
    int                                screenWide_ = 80, screenHigh_ = 24;  // the columns and lines that the terminal shows
    bool                               lateStop_   = false;  // Ctrl+C waits until the first program's conversation over a bus is over,
    double                             lateStopBy_ = 0.0;    // and no longer than until then (s)
    int                                next_ = 0;   // the number of the next program, and of the next stream
    int                                lost_ = 0;
    int                                shell_ = 0;  // the shell at the terminal
    int                                shown_ = 0;  // a later run of the computer's own program: it is the one to look at
    double                             now_ = 0.0;
    double                             since_ = 0.0, had_ = 61.0;  // when it started, and how long it had been on by then
    double                             load_[3] = {0.12, 0.08, 0.05};  // the load, as uptime shows it,
    double                             loadAt_ = 0.0, loadSum_ = 0.0;  // when it was last looked at (s), and what all programs had had by then (s),
    double                             gone_ = 0.0;  // of which so much belongs to programs that have ended
    double                             patience_ = 0.0;
    bool                               down_ = false;  // it has been shut down
    bool                               starts_ = true;
};

const std::vector<Entry>& linuxEntries();  // the module _linux
const std::vector<std::string>& linuxCommands();  // the names of the commands that the lab's Linux has (books_linux.cpp)
// The shell and the commands are programs in the lab's Python. They take their libraries from the lab alone: a file re.py of the user must
// not break ls. Only while these programs themselves are being worked on is this true, and then a file of the board replaces a part of them.
extern bool linuxOpen;
bool linuxCommand(const std::string& name);
bool linuxSbin(const std::string& name);  // is it one of those that lie in /usr/sbin, and not in /usr/bin?

}  // namespace ckt
