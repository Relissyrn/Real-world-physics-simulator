// =============================================================================
//  circuit/air.hpp  -  the wireless network of a circuit: who is in it, and what they say to each other
// =============================================================================
//  Boards with a radio join the network of a router, or of a board that is an access
//  point itself. They get an address there, find each other by name, and talk: streams
//  of bytes (TCP), datagrams (UDP) and ESP-NOW. The router knows the time, and passes
//  messages on (an MQTT broker). Nothing of it ever leaves the lab, but for a browser
//  on this computer that is let in as one more member.
//
//  Everything has its time. The programs of a circuit go on side by side, none much
//  further than the others; what one of them does can be noticed by another one kLag
//  later at the soonest, so each may look at the network as far as that is certain
//  (reach()). What is on its way to somebody lies in their inbox, in the order of
//  time, and is carried out when their program has got there; if it waits, that wakes it.
// =============================================================================
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

using Address = std::uint32_t;                       // 192.168.1.2 is 0xC0A80102
std::string addressText(Address a);
bool        addressOf(const std::string& s, Address& a);
constexpr Address kEverywhere = 0, kEveryone = 0xFFFFFFFFu, kSelf = 0x7F000001u;  // 0.0.0.0, 255.255.255.255, 127.0.0.1
constexpr Address kOutside = 0xCB007101u;            // 203.0.113.1: the few names of the internet that the router answers for itself
std::string macText(std::uint64_t mac);              // "24:6f:28:00:00:07"
std::string lower(std::string s);
constexpr std::uint64_t kAllMacs = 0xFFFFFFFFFFFFull;

constexpr double kLag     = 5e-4;                    // s: sooner nobody notices what another one does
constexpr double kHearing = -92.0;                   // dBm: weaker than that nothing can be made out
constexpr double kEver    = 1e300;                   // s

struct Door {                                        // where somebody can be reached
    Address at   = kEverywhere;
    int     port = 0;
};

// How a kind of board talks.
struct Voice {
    double rate    = 1.2e6;                          // bytes a second, at best
    double delay   = 1.2e-3;                         // s: that its radio and its software need for a small message
    size_t room    = 5744;                           // bytes of a stream that wait to be sent, and as many that wait to be fetched
    double joins   = 1.8;                            // s until it is in a network, with an address
    double gives   = 3.0;                            // s after which a call that nobody answers has failed
    bool   dozes   = false;                          // it saves power: when it has not talked for a while, it only listens at the router's beacons
    size_t parcels = 6;                              // so many datagrams wait to be fetched
    size_t ends    = 10;                             // so many conversations at a time
    double awake   = 0.05;                           // s: so long one that saves power goes on listening after it has talked
};

struct Parcel {
    double      at = 0.0;
    Door        from;
    std::string bytes;
};

// What was said, for whoever wants to see it.
struct Saying {
    double      at   = 0.0;
    int         from = 0, to = 0;                    // stations; to: 0 everyone, or nobody
    char        kind = 'T';                          // 'C' a call that was answered, 'R' one that was not, 'T' bytes of a stream, 'U' a datagram, 'N' a name asked for, 'X' one that nobody has, 'J' joined, 'L' left, 'E' ESP-NOW
    int         port = 0;                            // at which the conversation began: what kind it is
    long long   talk = 0;                            // which conversation
    std::string bytes;                               // the first ones
    size_t      size = 0;                            // how many there were
    double      last = 0.0;                          // when the last of them were said
    int         cell = 0;                            // in whose network; 0: from radio to radio
};

class Air {
public:
    enum class Link { Off, Seeks, NoSuchName, WrongWord, On, Lost };
    enum class Way { Waits, On, Refused, Nobody, Broken };  // of a call. Broken: it was on, and the other side has thrown it away

private:
    struct Event {
        enum What { Call, Answer, Bytes, Got, Room, End, Reset, Datagram, Name, Named, Ping, Pong, Joined, Radio, Radioed, Again } what = Bytes;
        double        at = 0.0;
        long long     count = 0;
        int           to = 0, from = 0;              // stations
        int           end = -1, other = -1;          // whose it is, and where it comes from
        Door          here, there;                   // at the receiver, and of the sender
        long long     n = 0;
        std::uint64_t mac = 0;
        bool          woken = false;                 // it has already waited for the router's beacon
        std::string   bytes;
    };

public:
    // ---- Who there is. A station is known by the number of its part.
    struct Wish {                                    // the network that a station is to join
        std::string name, word;
        bool        on = false, again = true;        // again: it goes on trying
        int         round = 0;                       // which attempt this is
    };
    struct Member {
        int     cell = 0;                            // whose network
        Address ip   = 0;
        double  since = 0.0;
        Link    link = Link::Off;
    };
    struct Station {
        int           id = 0;
        std::string   name;                          // under which it is known: "raspberrypi"
        std::string   part;                          // on the sheet: "PI1"
        std::string   local;                         // "esp32" of "esp32.local"; empty: it does not tell
        std::uint64_t mac = 0;
        Voice         voice;
        double        metres = 3.0;                  // to the router
        std::uint64_t alias  = 0;                    // another MAC that its program has chosen
        int           channel = 1;                   // to which its radio listens as long as it is in no network
        int           number = 0;                    // the last one of the address that a router gives to it; 0: the next free one
        Address       fixed = 0;                     // the one that its program insists on
        std::string   given;                         // its name as long as no program gives it another one
        bool          router = false, broker = false, on = false;
        bool          homely = false;                // it joins the router by itself: a Raspberry Pi, whose system knows the password
        bool          tunes = false, talks = false;  // its radio is switched on; its program has used the network
        bool          apart = false;                 // it was told to leave its network: it joins none by itself until it is told to join, or its radio is switched on anew
        std::function<double()>             clock;   // sooner its program does nothing. None: it only answers
        std::function<void(double)>         wakes;   // something has come for it
        std::function<void(double, double)> sends;   // from, until: its radio does
        Wish          wish;
        Member        is;
        Link          vain = Link::Off;              // why it did not get what it wishes, if it did not
        // The network that it makes itself: the router's, or an ESP32's
        std::string   cell, word;                    // its name and its password; no name: none
        Address       base = 0;                      // of the network: 192.168.1.0
        int           mine = 1;                      // and the number that it has in it itself
        std::map<std::string, Address> leads;        // names for its guests; "*": all that nobody else has
        double        open = 0.0;                    // since when
        int           most = 32;
        bool          hidden = false;
        std::map<int, Address> leases;
        double        busy = 0.0, spoke = -kEver;    // until when it is sending; when it was last awake
        double        comes = kEver;                 // when the next thing comes for it

    private:
        friend class Air;
        std::deque<Event> in;
    };
    Station&       station(int id);                  // makes it if it is new
    const Station* find(int id) const;
    void           remove(int id, double t);
    void           power(int id, double t);          // it has power now, and can be heard
    const std::map<int, std::unique_ptr<Station>>& stations() const { return stations_; }
    void           quiet(int id, double t, bool power);  // its program is over; power: the board is dead, and its radio with it
    void           clear();                          // the lab begins at 0 again. Addresses stay as they were

    // ---- Networks
    struct Found {
        std::string name;
        int         cell = 0;
        double      dbm = 0.0;
        bool        open = false;
    };
    void               join(int id, const std::string& name, const std::string& word, double t, double takes = -1.0);
    void               leave(int id, double t);
    void               opens(int id, const std::string& name, const std::string& word, Address own, double t);  // an access point of its own, with this address; no name: it closes
    void               serves(int id, bool on, double t);  // its broker does
    void               check(double t);              // who is too far away now, or in a network that is not there any more?
    void               fix(int id, Address a);       // the address that it wants to have in the network that it joins; 0: whatever it is given
    int                channelOf(int id) const;      // on which it can be heard: that of its network, if it is in one
    std::uint64_t      macOf(int id) const;
    std::vector<Found> around(int id) const;         // that it can hear, the strongest first
    std::vector<int>   guests(int id) const;         // who is in the network of this station
    double             dbm(int a, int b) const;      // how strong one hears the other
    Address            addressIn(int id) const;      // that it has in the network it has joined, or 0
    Address            ownAddress(int id) const;     // in the network that it makes, or 0

    // ---- Time
    double horizon(int id) const;                    // up to there it is certain what comes for this one
    bool   reach(int id, double t);                  // may it look at the network at t? What has come till then has been carried out
    bool   next(int id, double t);                   // carries out the next thing that comes for this one up to t; false: there is none
    double soonest() const;                          // before that nothing comes for anybody
    double longest() const;                          // s: with steps that are no longer the programs hear each other in time
    bool   settle(int id, double t, bool one = false);  // carries out what has come: for this one up to t, for the others as far as they are; one: only its first

    // ---- Conversations: ends with numbers, which a program asks about when it has got to t
    int    open(int id, bool stream);                // -1: it has too many already
    bool   bind(int end, Door here);                 // false: somebody has that port
    bool   listen(int end, size_t callers, double t);
    void   call(int end, Door there, double t);
    Way    way(int end) const;
    int    accept(int end);                          // the end of the next one that has called, or -1
    size_t put(int end, const char* p, size_t n, double t);     // how many bytes have found room
    size_t get(int end, char* p, size_t most, double t, bool look = false);  // look: they stay there
    size_t waits(int end) const;                     // so many bytes can be fetched; of one that listens: callers; of datagrams: how many
    size_t room(int end) const;                      // so many can be put
    bool   over(int end) const;                      // the other side says no more, and all that it said has been fetched
    void   shut(int end, double t);                  // this side says no more
    void   close(int end, double t);
    void   send(int end, Door to, const std::string& bytes, double t);
    void   hears(int end, Door from);                // datagrams of this one only
    bool   take(int end, Parcel& p, bool look = false);
    Door   here(int end) const;
    Door   there(int end) const;
    bool   isOpen(int end) const { return ends_.count(end) != 0; }
    bool   listens(int end) const;
    bool   streams(int end) const;                   // not datagrams
    bool   speaks(int end) const;                    // it has not said that it says no more
    std::vector<int> listening(int id) const;        // the ports at which it can be called

    // ---- Names, and how long a message takes there and back
    int  ask(int id, const std::string& name, double t);
    bool told(int question, Address& a);             // false: no answer yet. a = 0: there is no such name
    int  ping(int id, Address to, double t);
    bool pinged(int question, double& took);         // took < 0: nobody has answered

    // ---- ESP-NOW: from radio to radio, without a network
    struct Now {
        double        at = 0.0, dbm = 0.0;
        std::uint64_t from = 0, to = 0;
        std::string   bytes;
    };
    struct Sent {
        std::uint64_t to = 0;
        bool          well = false;
    };
    void shout(int id, std::uint64_t to, const std::string& bytes, double t);
    void hearkens(int id, bool on);
    bool heard(int id, Now& n, bool look = false);
    bool sent(int id, Sent& s);                      // what has become of the ones that it has sent

    const std::deque<Saying>& said() const { return said_; }
    long long                 saidInAll() const { return saidInAll_; }

    double epoch = 0.0;                              // s since 1970 at the lab's time 0, for whoever asks the router

private:
    struct End {
        int    id = 0;                               // whose
        bool   stream = true, listens = false, shut = false, ended = false, closed = false, fin = false;
        bool   served = false;                       // the router itself is at this end, or the broker that runs on a board
        Way    way = Way::Waits;
        Door   here, there;
        int    other = -1, station = 0;              // the end on the other side, and whose that is
        double since = 0.0;
        long long talk = 0;
        int    port = 0;                             // of whoever was called
        std::deque<std::string> in;
        size_t used = 0, held = 0;                   // of the first piece: so much has been fetched; all that waits
        size_t room = 0, window = 0, fetched = 0;    // for what is to be sent: here, and at the other side
        std::string out;                             // the other side has no room for it yet
        double last = 0.0;                           // when the newest piece arrives
        bool   later = false;                        // it is tried again already
        int    tries = 0;
        std::deque<int> callers;
        size_t most = 0;
        std::deque<Parcel> parcels;
        // A guest of the broker
        std::string part;                            // what is not a whole message yet
        std::string client;
        bool   greeted = false, willStays = false;
        int    willGrade = 0;
        std::string willTopic, will;
        std::vector<std::pair<std::string, int>> wants;
        double heard = 0.0, alive = 0.0;             // when it was last heard of; for how long it may be silent
    };
    struct Question {
        bool    done = false;
        Address a = 0;
        double  at = 0.0, took = -1.0;
    };

    End*       end(int k);
    const End* end(int k) const;
    Station*   at(const Station& from, Address a);   // who has this address, for somebody
    Address    addressFor(const Station& s, const Station& b) const;  // under which b sees s
    bool       reaches(const Station& a, const Station& b) const;
    double     wayTo(Station& a, const Station& b, size_t bytes, double t, bool stream);  // when it arrives; kEver: it is lost
    double     nod(const Station& a, const Station& b) const;  // how long a small answer takes that is not worth to be reckoned with
    void       post(Event e);
    void       carry(const Event& e);
    void       push(int k, double t);
    void       finish(int k, double t);
    void       drop(int k) { ends_.erase(k); }
    void       joined(Station& s, double t);
    void       lose(Station& s, double t);
    void       seek(Station& s, double at);
    void       say(Saying s, bool goesOn = false);
    int        freePort(int id);
    // What the router answers (air_router.cpp)
    Address    named(const Station& asked, const std::string& name) const;
    void       tellTime(const Event& e);
    void       serve(int k, double t);
    bool       message(int k, int type, int flags, const std::string& body, double t);  // false: the conversation is over
    void       publish(const std::string& topic, const std::string& payload, int grade, bool stays, int broker, double t);
    void       gone(int k, double t);                // one of the broker's guests is, without a word
    void       reply(int k, const std::string& bytes, double t);

    std::map<int, std::unique_ptr<Station>> stations_;
    std::map<int, End>                      ends_;
    std::map<int, Question>                 questions_;
    std::map<int, std::deque<Now>>          now_;
    std::map<int, std::deque<Sent>>         sent_;
    std::map<int, bool>                     hearkens_;
    std::map<std::pair<int, std::string>, std::string> kept_;  // the brokers': the last message to a topic, for whoever comes later
    std::deque<Saying>                      said_;
    long long                               count_ = 0, saidInAll_ = 0;
    int                                     newest_ = 0, ports_ = 0, packets_ = 0;
};

// In words what was said: "GET /led/on", "200 OK, text/html", "publish home/temperature: 21.5".
std::string sayingText(const Saying& s);

// MQTT: is the first message of these bytes a whole one? Its length with its head, or 0.
size_t mqttLength(const std::string& s, size_t from = 0);
bool   mqttMatches(const std::string& filter, const std::string& topic);

}  // namespace ckt
