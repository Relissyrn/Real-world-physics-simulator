// =============================================================================
//  circuit/camera.hpp  -  cameras, and what stands before them
// =============================================================================
//  A camera hangs on a ribbon at a computer's connector. Billions of bits go over
//  that ribbon each second, so its wires are not simulated: the computer gets the
//  pictures at the moments at which they would be there, exposed and noisy as they
//  would be.
//
//  What a camera sees stands right before it: a sheet that somebody draws on, a
//  picture, the double pendulum of the same circuit, or a chart with known colours.
// =============================================================================
#pragma once

#include "device.hpp"
#include "pictures.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace ckt {

// ---- The cameras that one can buy ---------------------------------------------------------------------------------------------------
struct SensorMode {
    int    w, h;                 // dots of its pictures
    int    x, y, wide, high;     // the part of the sensor that they show
    double hertz;                // so many of them in a second at most
};
struct Retina {
    const char*             key;      // "imx708", as libcamera calls it
    const char*             name;
    int                     w, h;     // dots
    int                     cell;     // nm: how wide each of them is
    double                  speed;    // of its range, for each lux and second, with the lens in front of it
    double                  holds;    // electrons: its range
    double                  noise;    // electrons, whenever it is read
    double                  least, most;  // what it can amplify
    double                  amps;     // that it needs while it runs
    double                  blurs;    // dots that a point becomes wider for each dioptre that it is out of focus; 0: it is always sharp
    double                  red, blue;    // what these have to be amplified, beside green, in the light of a room
    bool                    ribbon;   // for a Raspberry Pi; false: for an ESP32
    std::vector<SensorMode> modes;    // from the smallest to the largest
};
const std::vector<Retina>& sensors();  // in the order of the part's field "camera"

// ---- A picture that it takes ----------------------------------------------------------------------------------------------------------
struct Shot {
    double        starts = 0.0, exposure = 0.01;  // s: when its first row begins to gather light, and for how long
    double        read   = 0.0;                   // s: so much later the last row does (they are read one after the other)
    double        gain   = 1.0;                   // all in all
    double        red = 1.0, blue = 1.0;          // beside green; 1: as it should be
    double        bright = 0.0, contrast = 1.0, colours = 1.0;  // as the program wants it: 0, 1, 1 changes nothing
    double        lens = 0.0;                     // dioptres: the distance that it is sharp at, if it can focus
    int           x = 0, y = 0, wide = 0, high = 0;  // the part of the sensor
    bool          mirrored = false, upsideDown = false;
    std::uint32_t dice = 0;                       // for its noise
};
struct Glance {  // how much light comes from there, as parts of what a white sheet gives back
    double mean = 0.2, top = 0.8;  // on the whole, and where it is brightest
};

// A picture that somebody has ordered: it is taken when its time has come, however late it is wanted.
struct Print {
    Shot    how;
    int     w = 0, h = 0;
    Picture is;                    // empty: it has not been taken yet
};

class Camera {
public:
    virtual ~Camera() = default;
    // A double pendulum of the circuit, how long its arms are (m) and how heavy its balls (kg); null: there is none. And whether the ribbon leads to a computer.
    virtual void          faces(const Device* pendulum, double upper, double lower, double ball1, double ball2) = 0;
    bool                  joined = false;
    double                flash  = 0.0;                                  // how bright the light on the computer's board is, 0 to 1
    virtual const Retina& sensor() const = 0;
    virtual double        lux() const = 0;                               // that falls on what is before it
    virtual double        dioptres() const = 0;                          // how close that is
    virtual void          take(const Shot& how, Picture& to) = 0;        // 'to' has its size already; red, green, blue
    virtual void          order(const std::shared_ptr<Print>& p) = 0;    // take it when its time has come
    virtual Glance        glance(int x, int y, int wide, int high) = 0;  // at a part of what the sensor sees
    virtual void          look(Picture& to) = 0;                         // what is before it, for the lab: without noise, all that the sensor sees
    virtual unsigned      changes() const = 0;                           // another number: it is not what it was
    // The picture that a program had last, for the lab to show.
    struct Use {
        double at = -1.0;                       // s; below 0: none yet
        int    x = 0, y = 0, wide = 0, high = 0, w = 0, h = 0;
        double exposure = 0.0, gain = 1.0;
    };
    Use use;
};

// ---- What is drawn on the sheet: the text of the part, one line for each stroke ----------------------------------------------------------
struct Stroke {
    int              ink = 0;       // black, red, green, blue, or 4: white, which wipes it out
    int              width = 60;    // all in thousandths of the sheet's height
    std::vector<int> x, y;          // from its middle
};
std::vector<Stroke> strokesOf(const std::string& text);
std::string         lineOf(const Stroke& s);
extern const std::uint32_t kInks[5];
extern const char* const   kPictureFile;  // the picture before it, among the part's files

// ---- A camera that runs: one picture after the other ----------------------------------------------------------------------------------------
struct Taken {
    long long number = -1;
    double    ready  = 0.0;                    // s: when the program can have it
    double    lasts  = 0.0;                    // s: until the next one
    double    gain = 1.0, digital = 1.0;       // the sensor's amplifier, and what is multiplied afterwards
    int       focus = 0;                       // 0: it does not, 1: it looks for it, 2: it has found it
    bool      steady = true;                   // the exposure is what it should be
    Shot      shot;
};
class Stream {
public:
    struct Wish {                              // what the program has set. 0: the camera finds it out by itself
        double exposure = 0.0, gain = 0.0, red = 0.0, blue = 0.0;
        double shortest = 1e-4, longest = 1.0 / 12.0;  // s: from one picture to the next
        double most  = 0.0;                    // what it may amplify at most; 0: all that it can
        double steps = 0.0;                    // brighter or darker by so many stops
        double bright = 0.0, contrast = 1.0, colours = 1.0;
        double lens = 1.0;                     // dioptres, if it is set by hand
        int    focus = 0;                      // 0: by hand, 1: once, 2: always
        int    x = 0, y = 0, wide = 0, high = 0;  // the part of the sensor; wide 0: all that the mode shows
        bool   mirrored = false, upsideDown = false;
        int    program = 0;                    // how it chooses between a longer exposure and more gain: 0 normal, 1 short, 2 long
    };
    void         begin(const Retina& s, const SensorMode& m, double now, bool warm);  // warm: it has just run
    void         set(const Wish& w, double now);
    const Wish&  wish() const { return wish_; }
    void         stop() { runs_ = false; }
    bool         runs() const { return runs_; }
    const SensorMode& mode() const { return mode_; }
    // The newest picture after number 'after' that is there by now, or else the next one: its 'ready' lies ahead. As long as it does, ask again.
    Taken        newest(Camera& c, double now, long long after);
    // The first one after number 'after' whose first row is read at 'since' or later.
    Taken        first(Camera& c, double since, long long after);
    const std::deque<Taken>& last() const { return frames_; }           // those that have been worked out
    const Taken* given(long long number) const;                         // one of the last ones
    double       refocuses = -1.0;                                      // s: when it was asked to focus once

private:
    Taken&       more(Camera& c);  // works out one more
    void         divide(double total, Taken& f) const;
    const Retina*     sensor_ = nullptr;
    SensorMode        mode_{};
    Wish              wish_, next_;
    double            due_ = 0.0;            // when next_ counts
    std::deque<Taken> frames_;
    double            clock_ = 0.0, total_ = 0.0, lens_ = 1.0;
    long long         count_ = 0;
    bool              runs_ = false, changed_ = false;
};

// The buffers of an ESP32: its driver fills them one after the other, whether anybody wants the pictures or not. What a program gets is the
// oldest: with a single buffer that is what the camera saw right after the last picture had been given back, however long ago that was.
class Buffers {
public:
    struct One {
        Taken                  f;
        std::shared_ptr<Print> print;                // null: it is taken when the program gets it
    };
    void       begin(int count, bool latest, int w, int h, double now);
    // What a program gets that asks now. It may have to wait until f.ready. Null: it has all the buffers itself.
    const One* front(Stream& s, Camera& c, double now);
    One        give(Stream& s, Camera& c, double now);  // the front
    void       back(Stream& s, Camera& c, double now);  // and the program has given one back

private:
    void            fill(Stream& s, Camera& c, double now);
    std::deque<One> waiting_;
    int             count_ = 1, lent_ = 0, w_ = 0, h_ = 0;
    bool            latest_ = false;
    double          since_ = 0.0;                    // since when the pictures go on by themselves, each pushing out an older one
    long long       last_ = -1;
};

std::unique_ptr<Device> makeCamera(const Part& p);

}  // namespace ckt
