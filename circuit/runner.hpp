// =============================================================================
//  circuit/runner.hpp  -  whatever runs a program
// =============================================================================
//  The lab's own virtual machine (machine.hpp) is one, and an emulated chip that
//  carries out real machine code (avr.hpp) is another. A computer does not care: it
//  hands over its pins, and the runner goes on step by step beside the circuit.
// =============================================================================
#pragma once

#include "script.hpp"
#include "windows.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

class Runner {
public:
    virtual ~Runner() = default;
    virtual void   start(double t) = 0;
    virtual double run(double until) = 0;   // when it did something that the circuit has to know, or 1e300
    virtual double clock() const = 0;       // 1e300 when it is over
    virtual bool   ahead() const { return false; }  // it goes on although what it has done has not happened yet
    virtual void   begins(double) {}        // the lab goes on, and may take so many seconds for it
    virtual bool   behind() const { return false; }  // it runs outside the lab, and has not come further than clock() yet
    virtual bool   halts() const { return false; }  // something is worked out for it, or it is behind: the circuit has to wait for it right at clock()
    virtual void   stir(double) {}          // something has come through the air that it may wait for
    virtual void   interrupt() = 0;
    virtual void   type(const std::string& text) = 0;
    virtual void   end() {}                 // Ctrl+D at a terminal: nothing more comes, for this once
    virtual void   suspend() {}             // Ctrl+Z there: what runs at the keys is stopped until somebody lets it go on
    virtual void   window(int, int) {}      // so many columns and lines its terminal shows from now on
    virtual bool   ended() const = 0;
    virtual int    at() const = 0;          // the line
    virtual const ScriptError& wrong() const = 0;
    virtual const std::string& said() const = 0;
    virtual long long          saidInAll() const = 0;
    virtual void               goesOn(const std::string& was, long long inAll) = 0;
    virtual void               keeps() {}  // the supply fails: what the board's memory for a sleep holds goes into PinHost::origin()
    virtual std::vector<std::pair<std::string, std::string>> knows() const = 0;  // its variables, or whatever else there is to look at
    virtual Windows*           windows() { return nullptr; }                    // the pictures that it shows
    virtual std::vector<std::shared_ptr<Mind>> minds() const { return {}; }     // the neural networks that it has loaded
    virtual std::vector<Unsaved> unsaved() const { return {}; }
    virtual std::vector<RayUse>  rays() const { return {}; }
};

// ---- Machine code -------------------------------------------------------------------------------------------------------------
bool                    looksLikeHex(const std::string& text);  // the text of an Intel HEX file, as compilers write it
std::unique_ptr<Runner> makeAvr(const std::string& hex, PinHost& pins, ScriptError& error);  // the chip of an Uno: avr.cpp
// What a compiler has written, as such a text: with notes on the lines of the source file and on its variables (elf.cpp).
bool looksLikeElf(const std::string& file);
bool codeOfElf(const std::string& file, const std::string& sourceName, std::string& code, std::string& wrong);

}  // namespace ckt
