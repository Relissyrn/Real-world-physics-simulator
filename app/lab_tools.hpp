// app/lab_tools.hpp - what makes programs for the circuit lab's boards: the Arduino IDE's own compiler, if it is on this computer.
#pragma once
#include "child.hpp"

#include "../circuit/boards.hpp"

#include <atomic>
#include <deque>

namespace dpapp {

// Sketches become machine code in the background, one after the other.
class SketchBuilder {
public:
    struct Job {
        int         part = 0, run = 0;  // whose program it is, and in which circuit
        bool        turnsOn = false;    // the board is to run machine code from now on
        ckt::Is     board   = ckt::Is::Uno;
        std::string text;
        ckt::Files  files;
    };
    struct Result {
        Job         job;
        std::string code;      // as avr.cpp runs it; empty: there is none, because
        std::string wrong;
        int         line = 0;  // of the sketch, or 0
    };
    ~SketchBuilder();
    static std::wstring compiler();           // where it is, or empty
    void start(Job job);                      // instead of one that is still under way for the same part
    void forget(int part);                    // it is not wanted any more
    bool works(int part) const;
    bool idle() const { return !now_ && waiting_.empty(); }
    bool take(Result& r);                     // the next one that is ready; call it now and then
    static void understand(const std::string& said, Result& r);  // what the compiler's messages mean for the sketch

private:
    struct Task {
        Result            result;
        Child             child;
        std::atomic<bool> dropped{false}, done{false};
        std::thread       thread;
    };
    static void           work(Task& t);
    std::deque<Job>       waiting_;
    std::unique_ptr<Task> now_;
};

}  // namespace dpapp
