// app/lab_python.hpp - this computer's own Python runs the program of a Raspberry Pi in the circuit lab (circuit/outside.hpp).
#pragma once
#include "child.hpp"

#include "../circuit/outside.hpp"

#include <cstdint>
#include <map>

namespace dpapp {

class PythonDoor : public ckt::Outdoors {
public:
    PythonDoor() = default;
    ~PythonDoor() override;                // the copies of the circuit's files go with it; what its programs have written stays
    PythonDoor(const PythonDoor&)            = delete;
    PythonDoor& operator=(const PythonDoor&) = delete;
    static const std::wstring& python();   // where it is; empty: there is none here
    // A program runs with the rights of whoever sits at this computer: only what they have agreed to is started.
    bool allowed(const std::string& text, const ckt::Files& files) const;
    void allow(const std::string& text, const ckt::Files& files);
    void circuit(int n) { circuit_ = n; }   // which one it is: its programs find none of another one's files
    std::wstring folderOf(int part) const;  // where the program of this part works; empty: it has not run yet

    bool                       may(const std::string& text, const ckt::Files& files, std::string& why) override;
    std::unique_ptr<ckt::Link> open(int part, const std::string& text, const ckt::Files& files, const ckt::Abode& like) override;

private:
    std::wstring place(int part) const;
    std::vector<std::pair<std::string, ckt::Files>> allowed_;
    std::map<std::wstring, std::map<std::string, std::uint64_t>> put_;  // what lies in these places because the circuit has it, and since when
    int circuit_ = 1;
};

std::string pythonSide();  // what a program meets there instead of a Raspberry Pi's libraries: lab_python_side.cpp

}  // namespace dpapp
