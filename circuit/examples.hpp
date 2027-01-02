// =============================================================================
//  circuit/examples.hpp  -  ready circuits to start from
// =============================================================================
#pragma once

#include "sheet.hpp"

#include <initializer_list>

namespace ckt {

struct Example {
    const char* key;
    const char* group;
    const char* title;
    const char* brief;     // one line
    Sheet (*make)();
    const char* brings = nullptr;  // a file from the program's own folder that its computer needs
};
const std::vector<Example>& examples();
const std::vector<Example>& lightExamples();  // the last groups of them
const std::vector<Example>& letterExamples();
const std::vector<Example>& cardExamples();
const std::vector<Example>& infraredExamples();
const std::vector<Example>& calledExamples();
const std::vector<Example>& controlExamples();
const std::vector<Example>& softwareExamples();
const std::vector<Example>& networkExamples();
const std::vector<Example>& wifiExamples();
const Example*              exampleNamed(const std::string& key);

// Draws a sheet from code. What it cannot find (a pin, a value) is collected in 'trouble'.
class Draft {
public:
    using Values = std::initializer_list<std::pair<const char*, double>>;
    Sheet       sheet;
    std::string trouble;

    Draft() = default;
    Draft(const char* title, const char* about) { sheet.title = title, sheet.about = about; }
    // 'turn' in quarters to the right; + 4: mirrored first. The part stays where it is until the next one is put.
    Part& put(Is is, const char* name, int x, int y, int turn = 0, Values values = {}, const char* model = nullptr);
    void  ground(int x, int y) { put(Is::Ground, "", x, y); }
    void  label(const char* text, int x, int y, bool left = false);
    void  probe(const char* name, int x, int y, bool left = false) { put(Is::Probe, name, x, y, left ? 4 : 0); }
    void  note(int x, int y, const char* text) { put(Is::Note, "", x, y).text = text; }
    // From pin to pin, over corners: "BT1.+ 0,2 S1.1".
    void  wire(const std::string& way);
    void  set(const char* option, double value) { sheet.setOption(option, value); }
    Sheet done();
};

}  // namespace ckt
