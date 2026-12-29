// =============================================================================
//  app/lab_browser.hpp  -  this computer's browser as one more guest of the lab's Wi-Fi
// =============================================================================
//  A board in the lab can have a web page. So that a real browser can open it, this
//  computer joins the board's network, as one more station. The lab listens at an
//  address of this computer's own that stands for the board's, 127.168.1.141 for
//  192.168.1.141, hands on every connection that comes there, byte by byte, and what
//  the board answers back. A page, its pictures, a camera's stream and WebSockets all
//  work so, since nothing of it is changed on the way.
//
//  Addresses that begin with 127 lead nowhere but to this computer itself: nobody else
//  can call there, and the boards cannot call anybody outside the lab. It begins when
//  somebody asks for a board's page, and ends with the circuit.
// =============================================================================
#pragma once

#include "../circuit/live.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace dpapp {

class Browser {
public:
    static constexpr int kId = -1;  // the number of its station (those of parts are positive)

    Browser() = default;
    ~Browser() { leave(nullptr); }
    Browser(const Browser&)            = delete;
    Browser& operator=(const Browser&) = delete;

    static int  portOf(const ckt::Air& air, int board);  // at which a board is likely to have its page, 0: at none
    std::string page(ckt::Live& live, int board, std::string& error);  // joins its network. What to write into a browser's address line, or nothing and why
    std::string address(const ckt::Air& air, int board) const;         // the same once it is there, else nothing
    bool        on() const { return cell_ != 0; }
    bool        asked() const;                           // somebody has called, and the lab has not noticed yet: it stands still
    size_t      many() const { return lines_.size(); }   // conversations at the moment
    void        before(ckt::Live& live, double seconds);  // the circuit is to go on so far: what the browser has said goes to the boards
    void        leave(ckt::Live* live);                  // it is over; live: where the boards are told so

private:
    using Socket = std::uintptr_t;
    struct Door {                                        // this computer listens there for a board
        Socket s    = 0;
        int    port = 0;                                 // another one than the board's if that is taken here; 0: it cannot
    };
    struct Line {                                        // one conversation: a socket here, an end in the lab
        Socket      s = 0;
        ckt::Door   to;
        int         end = -1;
        std::string in, out;                             // that the board has no room for yet, and that the browser has none for
        bool        half = false, told = false;          // the browser says no more; the board does not either, and the browser knows it
        double      since = 0.0;                         // by this computer's clock
    };
    void doors(const ckt::Air& air);
    void pumpAll(ckt::Air& air, double t);
    bool pump(Line& l, ckt::Air& air, double t);         // false: it is over
    void hangUp();                                       // all conversations, at once

    std::map<std::pair<ckt::Address, int>, Door> doors_;
    std::vector<Line>                            lines_;
    int    cell_  = 0;                                   // in whose network it is
    double until_ = 0.0, seen_ = 0.0;                    // sooner the browser does nothing new; the circuit's time when it was last looked at
    bool   busy_  = false;
};

}  // namespace dpapp
