// =============================================================================
//  circuit/sheet.hpp  -  the schematic: parts, wires, and what is connected
// =============================================================================
//  What touches is connected: two pins at the same place, a wire's end or corner
//  on another wire, a pin on a wire. Two wires that only cross are not. Labels
//  with the same name are connected without a wire, and so are all grounds.
//
//  tidy() brings the wires into order after a change: each then runs from pin or
//  junction to pin or junction, so that a part that is moved finds the ends of
//  its wires.
// =============================================================================
#pragma once

#include "parts.hpp"

#include <map>
#include <set>

namespace ckt {

struct Wire {
    int               id = 0;
    std::vector<Spot> pts;  // its corners; every stretch is horizontal or vertical
};

// Which pins and wires form a net.
struct Nets {
    int                           count = 0;      // nets are 1 ... count; 0 is ground
    std::vector<std::vector<int>> pins;           // by part and pin
    std::vector<std::vector<char>> loose;         // likewise: 1 if nothing is connected to the pin
    std::vector<int>              wires, ends;    // by wire: the net at its first point and at its last (the same, unless 'apart')
    std::vector<std::string>      names;          // of each net: "GND", a label's, or "N3"
    std::vector<Spot>             knots;          // junctions: they get a dot
    bool                          ground = false; // there is a ground symbol
    bool                          apart  = false; // every wire has a resistance of its own, so its ends are two nets
    int                           zeroPart = -1, zeroPin = 0;  // without one: whose pin counts as 0 V
};

struct Rect {
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    bool   holds(double x, double y, double around = 0.0) const { return x >= x0 - around && x <= x1 + around && y >= y0 - around && y <= y1 + around; }
    bool   meets(const Rect& o) const { return x0 <= o.x1 && x1 >= o.x0 && y0 <= o.y1 && y1 >= o.y0; }
    void   take(double x, double y) { x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1; }
};

class Sheet {
public:
    std::string       title, about;
    std::vector<Part> parts;
    std::vector<Wire> wires;
    // So much fits on a sheet: whatever can be made can also be saved, and opened again.
    static constexpr size_t kMostParts = 3000, kMostWires = 30000, kMostBytes = 16000000;
    bool        full() const { return parts.size() >= kMostParts; }
    size_t      bytes() const;                   // of memory that a copy of it takes, about

    // ---- Parts and wires
    int         add(Part p);                     // gives it an id and, if it has none that is free, a name; returns its place in 'parts'
    void        ownNetwork(Part& p) const;       // of a router that comes beside others: a network name that none of them has
    int         part(int id) const;              // its place in 'parts', or -1
    int         wire(int id) const;
    int         named(const std::string& name) const;
    bool        pinAt(const std::string& pin, Spot& at) const;  // "R1.2", "Q1.B", "PI1.GPIO17"
    std::string freeName(const std::string& letter) const;
    bool        rename(int id, const std::string& name);  // false: it is taken, or no name
    void        erase(const std::set<int>& ids);          // parts and wires
    void        join(const std::vector<Spot>& pts);       // a new wire
    void        tidy();
    // A part with two pins that lies on a wire takes the place of the stretch between them. True if it did.
    bool        insert(int id);

    // Moves what is in 'ids' (parts and wires); the wires from there to the rest follow.
    void        move(const std::set<int>& ids, int dx, int dy);
    void        turn(const std::set<int>& ids, int quarters);  // to the right, around their middle
    void        mirror(const std::set<int>& ids);
    void        shift(int wire, int stretch, int by);          // moves one stretch of a wire sideways

    // ---- Shapes
    Rect        box(const Part& p) const;                      // its body
    Rect        bounds() const;                                // of everything
    Rect        bounds(const std::set<int>& ids) const;

    // ---- Settings that belong to the circuit (the temperature of the air, the scope's window ...): words without blanks
    double      option(const std::string& key, double otherwise) const;
    std::string option(const std::string& key) const;           // "" if it is not set
    void        setOption(const std::string& key, double value);
    void        setOption(const std::string& key, const std::string& value);  // "" takes it away

    Nets        nets(bool apart = false) const;                // call it on a tidy sheet
    static int  length(const Wire& w);                         // in steps of the grid

    // ---- Files
    std::string save() const;
    std::string save(const std::set<int>& ids) const;           // only these, for the clipboard
    bool        load(const std::string& text, std::string& error);
    // The shift nearest to 'wish' that puts another sheet where nothing of this one is.
    Spot        room(const Sheet& piece, Spot wish) const;
    // Adds what 'text' holds, moved by (dx, dy); 'ids' gets the new parts and wires. False: there is no room, and nothing has changed.
    bool        paste(const std::string& text, int dx, int dy, std::set<int>& ids, std::string& error);

private:
    friend struct SheetChecks;  // circuit_tests.cpp
    int                                              next_ = 1;
    std::vector<std::pair<std::string, std::string>> options_;
    std::set<Spot>                                   moving(const std::set<int>& ids) const;
    static std::vector<int>                          grouping(const Nets& n);  // which pins are connected with each other
    std::vector<int>                                 meant(const std::map<Spot, Spot>& now, const std::set<int>& whole, const Nets& before) const;
    struct Lead {                 // a wire that has to be led anew
        size_t wire;
        Spot   a, b;              // where its ends are now
        bool   rigid;             // it has moved as a whole
    };
    void follow(const std::map<Spot, Spot>& now, const std::set<int>& whole, const Nets& before);
    void lead(std::vector<Lead> open, int attempt, std::vector<int>& hard);
};

// Finds ways for wires: short, with few corners, around the parts and across other wires only at right angles. Of two that
// are as good, the one that leaves a pin the way it points.
class Router {
public:
    // 'without': parts and wires that count as not there.
    explicit Router(const Sheet& s, const std::set<int>& without = {});
    std::vector<Spot> path(Spot a, Spot b) const;
    double            cost(const std::vector<Spot>& way) const;  // of a way that is there already
    bool              clean(const std::vector<Spot>& way) const;  // it touches nothing that it should not
    void              avoid(Spot s) { mark(s.x, s.y, kEnd); }

private:
    enum : unsigned char { kBody = 1, kPin = 2, kAcross = 4, kUp = 8, kEnd = 16 };
    unsigned char at(int x, int y) const { return x < x0_ || y < y0_ || x >= x0_ + w_ || y >= y0_ + h_ ? static_cast<unsigned char>(0) : map_[static_cast<size_t>((y - y0_) * w_ + (x - x0_))]; }
    void          mark(int x, int y, unsigned char what);
    double        enter(int x, int y, bool across) const;        // what a step to this place costs
    double        aside(Spot pin, int dx, int dy) const;         // ... and to leave a pin in this direction
    int                        x0_ = 0, y0_ = 0, w_ = 0, h_ = 0;
    std::vector<unsigned char> map_;
    std::map<Spot, Spot>       points_;                          // which way a pin points
};

// Reads "3,-4"; false: it is no place, or one too far out.
bool        readSpot(const std::string& text, Spot& at);
// "4.7 kΩ", "2N3904", "5 V, 50 Hz": what stands beside a part.
std::string valueOf(const Part& p);
// The whole circuit as a netlist for SPICE; what SPICE has no model for becomes a comment.
std::string spiceOf(const Sheet& s);
// A part's pin that people take as 0 V (a battery's minus, a computer's GND), or -1.
int bottomOf(const Part& p);

}  // namespace ckt
