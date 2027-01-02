// =============================================================================
//  circuit/live.hpp  -  a sheet that is switched on
// =============================================================================
//  Live builds the devices and nets of a sheet, runs them, and takes over every
//  change while they run: another value on the spot; other connections by building
//  the circuit anew and going on with all charges, currents, temperatures and
//  programs as they were.
//
//  It also keeps what there is to look at: the course of the traces for the scope,
//  the current in every wire, how near each part is to its limits, and what
//  happened (a part that burnt out, a computer that restarted).
// =============================================================================
#pragma once

#include "boards.hpp"
#include "sheet.hpp"

#include <memory>

namespace ckt {

struct Channel {
    int         part = 0;              // its id; 0: this place is free
    int         what = kTraceVolts;
    std::string name;                  // "V(out)", "I(R1)"
    const char* unit = "V";
};

// The course of up to eight traces, in bins. A bin holds one step of the simulation, or several short ones: then their
// smallest and largest values and their integrals.
class Record {
public:
    static constexpr int kMost = 8;
    struct Bin {
        double t0 = 0.0, t1 = 0.0;
        float  first[kMost], last[kMost], low[kMost], high[kMost];
        double area[kMost], square[kMost];  // of v dt and of v² dt
        int    rises[kMost];                // how often it rose through its middle, and when first and last (s after t0)
        float  rise[kMost], again[kMost];
        unsigned char every[kMost];         // and how many rises make up a period, as it seemed then; 0: it does not repeat
    };
    struct Figures {
        bool   any = false;
        double mean = 0.0, rms = 0.0, low = 0.0, high = 0.0, hertz = 0.0;  // hertz 0: no period to be seen
    };
    void       clear();
    void       add(double t, const double* v, double width, bool jump = false);  // straight on from the last values, or at once; 'width': how long a bin may be
    void       leap() { fresh_ = true; }                      // the next values do not go on from the last ones
    size_t     count() const { return count_; }
    const Bin& operator[](size_t i) const { return bins_[(head_ + i) % bins_.size()]; }
    double     from() const { return count_ ? (*this)[0].t0 : 0.0; }
    double     to() const { return count_ ? (*this)[count_ - 1].t1 : 0.0; }
    size_t     find(double t) const;                          // the first bin that ends after t; count() if there is none
    bool       at(int trace, double t, double& v) const;
    Figures    figures(int trace, double t0, double t1, bool period = true) const;
    // Where a picture 'width' long begins, at t1 - width at the latest, so that a wave that repeats stands still in it: at a
    // rise, the one after the longest pause. -1 if it does not repeat.
    double     still(int trace, double t1, double width) const;

private:
    struct Rises {                 // through the middle
        std::vector<double> at;    // the latest ones, as far back as they repeat; none if a bin holds too many to tell them apart
        int                 every = 0;
        double              hertz = 0.0;
    };
    Rises rises(int trace, double t0, double t1, double low, double high) const;
    struct Counter {  // of the rises: step by step, so that it is right however much time a bin holds
        double low = kNever, high = -kNever, lowWas = kNever, highWas = -kNever, since = 0.0, at = -1.0;
        bool   below = false;
        double latest[12] = {};
        int    rises = 0;          // of them that are in 'latest'
    };
    void             count(Bin& b, int i, double t, double v, double span, bool jump);
    std::vector<Bin> bins_;
    size_t           head_ = 0, count_ = 0;
    bool             fresh_ = true;
    double           t_ = 0.0, v_[kMost] = {};
    Counter          counters_[kMost];
};

struct Event {
    enum Kind { Burnt, Board, Script, Spark } kind = Burnt;
    double      t = 0.0;
    int         part = 0;  // its id
    std::string text;
};

// How near a part is to one of its limits.
struct Limit {
    const char* what = "";
    double      now = 0.0, most = 0.0, allowed = 1.0;  // now; at most so far; what it is made for
    const char* unit = "";
    double      lasting = 0.0;                         // on average, over about the scope's window; right after the start it counts what was before as nothing
    double      mean = 0.0;                            // on average since the start, then over about the scope's window
    bool        slow = false;                          // it harms by what it is on average, as heat does; a voltage harms at once
};

class Live {
public:
    // ---- The circuit
    void update(const Sheet& s);       // takes over what has changed
    void restart();                    // off and on again: t = 0, everything cold and whole
    void program(int id);              // a computer gets the program that its part holds now, and starts it
    void program(int id, const std::string& text, const Files& files);  // ... or this one
    bool edited(int id) const;         // that program is not the one that runs
    void replace(int id);              // a new part in the place of a burnt one
    void hold(int id, int what, double x, double y);  // a hand pulls something of a part (a pendulum's ball 1 or 2) towards this place, seen from its middle; 0: lets go
    void forget();                     // the largest values so far

    // ---- Time
    double run(double seconds, double budget);  // goes on, computing for 'budget' seconds at most; returns how far it got
    double time() const { return engine_ ? engine_->time() : 0.0; }
    void   window(double seconds);              // how much time the scope shows: sets how fine the steps are
    Outdoors* doors = nullptr;                  // where programs can run outside the lab. Before the first update(); null: nowhere
    double window() const { return window_; }
    const std::string& error() const;           // why it cannot go on
    int    errorPart() const;                   // the id of the part that this is about, or 0
    int    errorNet() const { return engine_ ? engine_->errorNet() : 0; }

    // ---- What there is to see. Parts are given by their place in sheet().parts
    const Sheet&   sheet() const { return sheet_; }
    const Nets&    nets() const { return nets_; }
    Engine*        engine() { return engine_.get(); }
    const Engine*  engine() const { return engine_.get(); }
    int            deviceOf(int part) const { return part >= 0 && part < static_cast<int>(device_.size()) ? device_[static_cast<size_t>(part)] : -1; }
    const Device*  device(int part) const;      // none for a ground, a label, a note, a probe
    Computer*      computer(int part);
    const Computer* computer(int part) const;
    Camera*        camera(int part);
    bool           eraseOnCard(int part, const std::string& path);  // what programs have put on a memory card; false: it is not there
    // The displays, sensors and other parts that a computer's pins lead to and that it can talk to over a bus.
    const std::vector<int>& partners(int part) const {
        static const std::vector<int> none;
        return part >= 0 && part < static_cast<int>(partners_.size()) ? partners_[static_cast<size_t>(part)] : none;
    }
    // The other computers that answer to an address over I²C, on wires that pins of this one lead to: their parts, and which of the
    // two ports of each it is (Computer::attending).
    struct Neighbour {
        int part, port;
    };
    std::vector<Neighbour> callees(int part) const;
    // Bytes have just gone by on this net without their edges, though a scope looks at it.
    Unseen         hidden(int net) const;
    // The scope has begun to look for the edges, but a message is still on its way without them: for how long (s). 0: no.
    double         blind() const;
    void           skip(double budget);  // past that at once, in long steps: there is nothing to be seen
    // The network between the computers.
    Air&           air() { return air_; }
    const Air&     air() const { return air_; }
    double         net(int n) const { return engine_ && n >= 0 && n <= engine_->nets() ? engine_->volts(n) : 0.0; }
    double         volts(int part, int pin) const;
    double         amps(int part, int pin) const;     // flowing into it
    double         across(int part) const;            // V, from its first main pin to its second
    double         through(int part) const;           // A, in at the first
    double         watts(int part) const;             // taken in
    struct Means {
        double volts = 0.0, amps = 0.0, watts = 0.0, rmsVolts = 0.0, rmsAmps = 0.0;
        bool   acVolts = false, acAmps = false;  // (of meter() only) it swings around zero, so that its RMS says more than its mean
    };
    Means          means(int part) const;             // of across(), through() and watts(), over about the scope's window
    // The same as a meter shows it: over the last moments only, so that it follows when something is turned; and over whole
    // periods while the voltage or the current repeats itself, so that the number stands still.
    Means          meter(int part) const;
    void           gate(double seconds) { gate_ = seconds; }  // how long such a moment is
    void           measureWires(bool seen = false);   // finds the current in every wire, for wireAmps(); seen: as seenAmps() has it
    double         wireAmps(int wire) const { return static_cast<size_t>(wire) < flows_.size() ? flows_[static_cast<size_t>(wire)] : 0.0; }  // from its first corner to its last
    double         wireVolts(int wire, bool end) const;
    // What an eye sees: the means over the last run(), that is over the time of one picture. (Looked at just once in each
    // picture, mains voltage and PWM would flicker.) Light it goes on seeing for a moment after it has gone.
    struct NetLook {
        double above = 0.0, below = 0.0, peak = 0.0;  // V: the mean of what is above ground and of what is below it, both counted as positive; the farthest from ground
    };
    NetLook          seenNet(int n) const;
    double         seenAmps(int part, int pin) const { return deviceOf(part) < 0 ? 0.0 : seenAt(deviceOf(part), pin); }
    void           persistence(double seconds) { persists_ = seconds; }  // how long it does (in the circuit's time). 0: the mean over the last run() alone
    double         seenLight(int part) const;         // of an LED or a lamp: Seen's kGlow
    double         seenColour(int part, int colour) const;  // of an RGB LED: Seen's kRed (0), kGreen (1) and kBlue (2)
    std::vector<Limit> limits(int part) const;
    double         strain(int part) const;            // V: at a transistor's gate, or at its base in reverse
    // Of a computer's pin: the highest voltage so far, against its ground, and the current that its protection diode had to take.
    double         pinPeak(int part, int pin, double& amps) const;
    // The current that it carries, one that lasts: what charges a wire at an edge is over in nanoseconds.
    double         pinLoad(int part, int pin) const;
    // Where the energy comes from and goes to, on average over about the scope's window: given = used + kept.
    struct Balance {
        double given = 0.0;            // W: what the sources put in, computers' USB supplies among them
        double used = 0.0;             // W: what becomes heat, light, sound and work
        double kept = 0.0;             // W: what goes into fields, moving masses and batteries (below 0: what comes back out of them)
        double stored = 0.0;           // J: what is in the fields and moving masses now
        double off = 0.0, amps = 0.0;  // W and A that do not add up at the moment: errors of the calculation
    };
    Balance        balance() const;
    std::vector<Event> events();                      // since the last time

    // ---- Traces: eight places; a trace keeps its place (and so its colour) as long as it exists
    const std::vector<Channel>& channels() const { return channels_; }
    double         channelNow(int place) const;
    Record         record;

private:
    struct Gauge {  // what a part had lately, for meter()
        struct Bin {
            double t0 = 0.0, t1 = 0.0;
            double sum[5] = {};  // V s, A s, J, V V s, A A s
        };
        static constexpr size_t kBins = 576, kPerGate = 64;
        std::vector<Bin> bins;       // the oldest one is written over
        size_t           count = 0;  // so far
        double           was[5] = {}, slope[5] = {}, bend[5] = {}, step = 0.0;  // of V, A, W, V V, A A at the end of the last step; its length
        bool             begun = false;
        const Bin& back(size_t k) const { return bins[(count - 1 - k) % kBins]; }  // the k-th before the latest
        void       add(double t, double h, double volts, double amps, double watts, double width);
        double     period(int of) const;             // s: how long the voltage (0) or the current (1) takes until it repeats; 0: it does not
    };
    struct Peak {
        double volts = 0.0, amps = 0.0, mean = 0.0, most = 0.0, flow = 0.0;  // most: of the mean power; flow: the mean of the current's size
        double now = 0.0;                                                    // the current as the scope would show it
        double strain = 0.0;                                                 // see strain()
        double weight = 0.0;                                                 // of the means so far, and their sums: see means()
        Means  sum;
        Gauge  gauge;
        struct Flow {
            double now = 0.0, most = 0.0, mean = 0.0;
        } colours[3];                                                        // of an RGB LED: as now, amps and flow
        struct Pin {
            float volts = 0.0f, clamp = 0.0f, flow = 0.0f, load = 0.0f;
        };
        std::vector<Pin> pins;                                               // a computer's: see pinPeak() and pinLoad()
    };
    struct Web {  // a net as its wires: how a current spreads in it
        struct Link {
            int    a, b, wire;  // wire -1: joined by a name
            double g;
        };
        struct Tap {
            int node, part, pin;
        };
        int                 nodes = 0;
        std::vector<Link>   links;
        std::vector<Tap>    taps;
        std::vector<double> l;  // Cholesky's factor, row by row
    };
    struct Eye {
        std::vector<int>    first;                      // of each device: where its terminals begin in 'amps'
        std::vector<int>    mixers;                     // the devices whose light has a colour that changes
        std::vector<double> above, below, amps, light, colours;  // by net, by net, by terminal, by device; three for each of the mixers
        std::vector<double> sums[5];                    // of them, times seconds
        std::vector<double> early[2];                   // of light and of colours: the first of two stages in which they come and go
        std::vector<double> peak, peakNow;              // by net
        double              time = 0.0;
        bool                past = false;               // light and colours are from before a change: what shines now counts until time goes on
        void begin(const Engine& e);
        void add(const Engine& e);
        void end(double persists);
        void renew();                                   // a value of the circuit has changed
    };
    struct Books {  // the energy's, by device of the engine
        std::vector<char>   source;
        std::vector<double> in, out, held;              // J in this run(): in at its terminals, turned into heat and so on; J in it as the run began
        std::vector<double> inNow, outNow;              // W at the last step
        double              air = 0.0, seconds = 0.0;   // J: into what couples coils that lie beside each other; how long this run() was
        std::vector<double> gives;                      // W, on average: what a source puts in
        double              used = 0.0, kept = 0.0, weight = 0.0;
        void begin(const Engine& e);
        void add(const Engine& e);
        void end(const Engine& e, double window);
    };
    double seenAt(int device, int pin) const;
    Part real(const Part& p) const;       // with its deviation, and the program that runs
    void build(bool keep);
    void weave();                         // the webs
    void lookAround();                    // tells the computers who looks at their pins, and what hangs there
    void tune(double t);                  // tells the network who can be heard in it
    void retrace();
    void sample();
    void settleDown();                    // a moment later the voltages and currents fit a change
    static bool hasDevice(Is is) { return is != Is::Ground && is != Is::Label && is != Is::Note && is != Is::Probe && is != Is::Router; }

    Sheet                       sheet_;
    Nets                        nets_;
    Air                         air_;
    std::unique_ptr<Hub>        hub_;          // where computers and the parts on their buses meet
    std::unique_ptr<Engine>     engine_;
    std::vector<int>            device_;       // by part
    std::vector<std::vector<int>> partners_;   // by part: see partners()
    std::vector<char>           carries_;      // by part: it belongs to the wires between a computer and a chip
    std::vector<std::vector<int>> reach_;      // by part: the nets that pins of a computer lead to, in rising order
    struct Glimpse {
        int net, part, pin;
    };
    std::vector<Glimpse>        glimpses_;     // the nets with a probe that a computer's pin leads to
    std::vector<int>            wireDevice_;   // by wire, with real wires
    struct Running {
        std::string text;
        Files       files;
    };
    std::map<int, Running>      running_;      // the program of each computer, by id
    std::map<int, std::string>  said_;         // the faults that were reported
    std::map<int, int>          restarts_;
    std::map<int, std::string>  mistakes_;
    std::set<int>               fresh_;        // parts that are to start as new
    std::vector<Peak>           peaks_;
    std::vector<Web>            webs_;
    std::vector<double>         flows_;
    Eye                         eye_;
    Books                       books_;
    std::set<int>               sparks_;       // nets that a spark has jumped off, and that this has been told of
    std::vector<Channel>          channels_ = std::vector<Channel>(Record::kMost);
    std::vector<Event>          events_;
    double                      window_ = 0.02, gate_ = 0.5, persists_ = 0.0;
    double                      shown_[Record::kMost] = {};  // see sample()
    std::string                 none_;
};

// Parts that put energy in from outside.
bool givesEnergy(Is is);
// What the sheet asks to be drawn: probes, meters and the parts that are marked, in the order of the sheet.
std::vector<Channel> channelsOf(const Sheet& s, const Nets& n);
// The two pins that a part's voltage is measured between.
void mainPins(const Part& p, int& a, int& b);

}  // namespace ckt
