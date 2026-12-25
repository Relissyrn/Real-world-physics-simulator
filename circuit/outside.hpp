// =============================================================================
//  circuit/outside.hpp  -  a program that runs outside the lab
// =============================================================================
//  A Raspberry Pi can run its program in a real Python, with all the packages that
//  are installed for it: as a process of its own on this computer. What the program
//  wants of its pins comes in over a link, and one of the lab's machines
//  (machine.hpp) does it, with the same libraries that the lab's own Python has.
//
//  Its time: what a thread computes outside is measured in cycles of the processor,
//  and counts as long as a Raspberry Pi would need for it. The circuit never goes on
//  further than that, for the thread may touch a pin next. While a thread waits for
//  an answer of the lab, or sleeps, the circuit is free to go on.
//
//  This file knows nothing of processes: whoever has some (app/lab_python.cpp)
//  brings the link.
// =============================================================================
#pragma once

#include "runner.hpp"

#include <cstdint>

namespace ckt {

class Link {
public:
    virtual ~Link() = default;                                               // that is the end of the process
    virtual void          send(const std::string& message, bool event) = 0;  // an answer to whom waits for one; an event comes unasked
    virtual bool          next(std::string& message) = 0;                    // false: there is none (yet)
    virtual void          wait(double seconds) = 0;                          // until one comes, so long at most
    virtual bool          gone() = 0;                                        // the process has ended, and nothing more will come
    virtual std::string   loose() = 0;                                       // what it has printed past the lab
    virtual std::uint64_t spent(long long thread) = 0;                       // cycles that one of its threads has computed so far; 0: all of them
    virtual bool          rests(long long thread) { return (void)thread, true; }  // it waits for something; false: it would go on if this computer let it
    virtual double        now() = 0;                                         // s: the time outside
};

struct Abode {                 // the computer that it is to be like
    double      call   = 2e-7;   // s: that a call of a small function takes there
    int         cores  = 4;
    double      memory = 4e9;    // bytes
};

class Outdoors {
public:
    virtual ~Outdoors() = default;
    virtual bool                  may(const std::string& text, const Files& files, std::string& why) = 0;  // whether this program may run there. If not: why; nothing if somebody has to allow it first
    virtual std::unique_ptr<Link> open(int part, const std::string& text, const Files& files, const Abode& like) = 0;  // null: it cannot be started
};

std::unique_ptr<Runner> makeOutside(const std::string& text, const Files& files, PinHost& pins, const Pace& pace, const Abode& like, Outdoors& doors, int part);

}  // namespace ckt
