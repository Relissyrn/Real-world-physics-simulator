// app/lab.hpp - the circuit lab (E): a schematic that one draws by hand, and that works while one draws it.
//
// The drawing and the calculation are in circuit/: a Sheet holds parts and wires, a Live runs them. The Lab shows both,
// and changes them with the mouse and the keys.
//   lab.cpp          time, undo, files, the mouse, keys, settings
//   lab_sheet.cpp    the sheet: what is under the mouse, moving, wiring; the wires, their voltages and currents
//   lab_symbols.cpp  the symbols of the parts, and the pictures of the mini-computers
//   lab_modules.cpp  the pictures of the modules that computers talk to, what displays show, and the list of what is said
//   lab_camera.cpp   the camera: what it sees, and drawing on that; the windows in which programs show pictures
//   lab_cards.cpp    memory cards: what they look like, and the files on them
//   lab_wifi.cpp     the router, who is in its network, and what goes through the air
//   lab_panel.cpp    the bar at the top, the shelf of parts, menus, tooltips and the ready circuits
//   lab_side.cpp     what is picked: its values, readings and limits, the program of a computer
//   lab_programs.cpp how programs come into being: from files, by the Arduino IDE's compiler (lab_tools.cpp), and where
//                    they run: also in this computer's own Python (lab_python.cpp)
//   lab_scope.cpp    the instruments: scope, spectrum, frequency response, sweep, noise
//   lab_text.cpp     a text being written
#pragma once
#include "app.hpp"
#include "lab_browser.hpp"
#include "lab_python.hpp"
#include "lab_text.hpp"
#include "lab_tools.hpp"

#include "../circuit/analysis.hpp"
#include "../circuit/camera.hpp"
#include "../circuit/examples.hpp"
#include "../circuit/review.hpp"
#include "../circuit/windows.hpp"

#include <functional>
#include <set>

namespace dpapp {

class Lab {
    friend struct AppChecks;  // app_tests.cpp

public:
    explicit Lab(App& app);
    Lab(const Lab&)            = delete;
    Lab& operator=(const Lab&) = delete;

    // ---- The program calls these while the lab is open
    void    layout();                                             // where everything is in the window
    void    frame(double dt);                                     // time goes on by dt seconds
    void    draw();
    bool    animating() const;                                    // the picture changes without input
    bool    awaited() const;                                      // a browser waits for the pages of the boards, whether the lab is seen or not
    void    mouseDown(float x, float y, int button, bool twice);  // 1: left, 2: middle, 3: right
    void    mouseMove(float x, float y);
    void    mouseUp(float x, float y, int button);
    void    mouseLost();                                          // another window has it now
    void    mouseWheel(float x, float y, double notches, WPARAM keys);
    bool    key(WPARAM key, LPARAM lp);                           // false: the program may have a use for it
    void    typed(wchar_t c);
    LPCWSTR cursor() const;
    bool    openFile(const std::wstring& path);                   // a .circuit file, or a program
    void    openFiles(std::vector<std::wstring> paths);          // several at once: a program, and what belongs to it
    static bool isProgram(const std::wstring& path);              // by its name
    static bool isText(const std::string& bytes);
    bool    takes(const std::wstring& path) const;                // a program, or a file for the computer or the card that is picked
    void    dropAt(float x, float y);                             // files are about to be let go of there: whoever lies there gets them
    D2D1_RECT_F sheetRect() const { return area_; }

    // ---- What is remembered from one start of the program to the next
    std::wstring settings() const;  // "lab ... = ..." lines
    void         setting(const std::wstring& key, const std::wstring& value);
    void         keepCircuit() const;
    void         bringCircuit();
    void         leave();  // the window goes back to what was there before

private:
    using Point  = D2D1_POINT_2F;
    using Box    = D2D1_RECT_F;
    using Colour = D2D1_COLOR_F;

    static constexpr float kStep = 14.0f;  // DIPs from one place of the grid to the next at 100 %
    static constexpr float kBarH = 46.0f;

    App& a_;

    // ---- The circuit and its time (lab.cpp) -----------------------------------------------------------------------------
    struct Before {  // to go back to
        ckt::Sheet    sheet;
        std::wstring  what;
        std::set<int> picked;
        int           run;  // which circuit it was (another one starts afresh)
        size_t        bytes = 0;
    };
    void before(const std::wstring& what, const std::string& group = "");  // call it, then change sheet_, then changed()
    void changed();
    void values();                    // only values have changed: no wire, no part
    void undoRedo(bool redo);
    void load(ckt::Sheet s, const std::wstring& what);  // another circuit
    void openExample(const ckt::Example& e);            // a ready one, with the file that it needs
    void afresh();                    // nothing of the last circuit goes on
    void restart();
    void pause(bool on) { paused_ = on; }
    void step();                      // a little further, and pauses
    double goOn(double seconds, double budget);
    void autoTime();                  // the scope's window and the speed that suit the circuit
    void setSpeed(double v);
    void setWindow(double seconds);
    void watchTime();                 // takes them from the sheet's options
    void newCircuit();
    void openDialog();
    void saveDialog(bool spice);
    void csvDialog();
    void copyPicked(bool cut);
    void paste();
    void event(const ckt::Event& e);
    std::wstring speedText(double v) const;
    static double round125(double v, int by = 0);  // the nearest of 1, 2 and 5 times a power of ten, or 'by' of them further on

    ckt::Sheet                sheet_;            // as it is drawn
    PythonDoor                door_;             // to this computer's own Python: some programs run there
    Browser                   browser_;          // of this computer, when it is in the network of the boards
    ckt::Live                 live_;             // as it works; while parts are being moved it still has the sheet from before
    std::set<int>             picked_;           // the ids of parts and wires
    std::vector<Before>       undo_, redo_;
    std::string               group_;            // changes of one kind right after each other are one step
    double                    groupT_  = -1e9;
    int                       run_     = 1;      // which circuit it is
    int                       version_ = 1;      // of the drawing
    bool                      paused_  = false;
    double                    speed_   = 1.0;    // simulated seconds a second
    double                    pace_    = 1.0;    // how much of that it manages
    double                    owed_    = 0.0;    // s of the circuit's time that the last frames could not compute, and the next ones may make up for
    double                    now_     = 0.0;
    double                    tickAt_  = 0.0;
    bool                      tick_    = true;   // this frame renews the numbers that would flicker too much to read
    std::vector<ckt::Finding> findings_;
    double                    reviewAt_ = 0.0, changedAt_ = 0.0;
    ckt::Live::Balance        balance_;
    std::vector<ckt::Event>   log_;              // what happened, the latest last
    std::wstring              file_;             // where it was saved or opened

    // ---- Widgets: drawn anew in every frame, each with what it does (lab_panel.cpp) --------------------------------------
    enum What {  // the first number of a widget's name
        wNone, wBar, wShelf, wSearch, wGroup, wTile, wGallery, wExample, wMenu, wItem, wEdit, wFold, wSplit, wTool, wMistake, wWords,
        wSide, wName, wText, wModel, wChoice, wDial, wRow, wValue, wFinding, wReading, wLimit, wTrace, wPart, wTabs, wCode, wConsole,
        wScope, wTag, wNetTag, wUnder, wLegend, wPaper, wOpened, wNet, wAir, wCard
    };
    enum class Icon { Play, Pause, Restart, Step, Undo, Redo, Up, Down, Right, Left, Close, Search, Stop };
    struct Id {
        int  what = 0, a = 0, b = 0;
        bool operator==(const Id& o) const { return what == o.what && a == o.a && b == o.b; }
        bool operator!=(const Id& o) const { return !(*this == o); }
        bool operator<(const Id& o) const { return what != o.what ? what < o.what : a != o.a ? a < o.a : b < o.b; }
    };
    struct Hot {
        Box                                     at{};
        Id                                      id;
        LPCWSTR                                 cursor = IDC_HAND;
        std::function<void()>                   click, twice;  // released where it was pressed; pressed twice
        std::function<void(float, float, bool)> drag;          // where the mouse is while it is held; true: pressed just now
        std::function<void(float, float)>       drop;          // where it was let go
        std::function<void(double, bool)>       wheel;         // notches; finely
        bool                                    steps = false;  // the wheel moves it in steps: whole notches only
        std::wstring                            title, tip, keys;
    };
    struct Dial {  // a number with a slider
        Id                          id;
        ckt::Field                  field{};
        double                      value = 0.0, usual = 0.0;  // usual: what a double-click sets
        bool                        sold  = false;             // the slider keeps to the values that parts are sold with
        std::function<void(double)> set;
    };
    struct Edit {  // a line being written
        Id                                       id;
        TextEdit                                 text{true};
        std::function<bool(const std::wstring&)> apply;  // false: that is no value
        bool                                     bad   = false;
        double                                   since = 0.0;
        float                                    scroll = 0.0f;
    };
    struct Item {  // of a menu
        std::wstring          label, hint;
        std::function<void()> act;
        bool                  on = false, head = false;  // ticked; a heading
        std::wstring          tip{};
    };
    struct Menu {
        bool              open = false;
        Box               by{};       // beside this
        float             width = 220.0f, scroll = 0.0f, most = 0.0f;
        std::vector<Item> items;
    };
    Hot&  hot(const Box& r, Id id, std::function<void()> click);  // cut to the clip in force
    bool  over(Id id) const { return hover_ == id && !held(); }
    bool  down(Id id) const { return grip_ == id; }
    bool  held() const { return hold_ != Hold::None; }
    const Hot* hotAt(float x, float y) const;
    void  clip(const Box& r);
    void  unclip();
    void  aim(float x, float y);                                  // what the mouse is over now
    double wholeNotches(Id over, double notches);
    void  nextValue(Id from, bool backwards);
    void  button(const Box& r, Id id, const std::wstring& label, bool on, std::function<void()> click, const wchar_t* tip = L"", const wchar_t* keys = L"");
    void  iconButton(const Box& r, Id id, Icon icon, std::function<void()> click, const wchar_t* tip = L"", const wchar_t* keys = L"", bool quiet = false, bool dead = false);
    void  link(float& right, float y, Id id, const std::wstring& label, std::function<void()> click, const wchar_t* tip = L"", const wchar_t* keys = L"");
    float chip(float x, float y, Id id, const std::wstring& label, bool on, std::function<void()> click, const wchar_t* tip = L"", const wchar_t* keys = L"");  // returns its width
    void  tick(float x, float y, float width, Id id, const std::wstring& label, bool on, std::function<void()> click, const wchar_t* tip = L"");
    void  section(const std::wstring& title, float& y);
    bool  folding(int which, const std::wstring& title, float& y);  // a heading that folds what is under it away
    void  dial(const Dial& d, float& y);
    void  line(const Box& r, Id id, const std::wstring& shown, FontId font, const Colour& colour, std::function<bool(const std::wstring&)> apply,
               const std::wstring& tip = L"");  // words that a click makes writable
    void  drawEdit(const Box& r, FontId font);
    void  beginEdit(Id id, const std::wstring& text, std::function<bool(const std::wstring&)> apply);
    bool  endEdit(bool apply);  // false: what was typed is no value, and typing goes on
    void  openMenu(const Box& by, float width, std::vector<Item> items);
    void  drawMenu();
    void  drawTip();
    void  drawIcon(Icon icon, float x, float y, const Colour& c);
    float paragraph(const std::wstring& s, float x, float y, float width, FontId font, const Colour& c, float lineH = 16.5f);  // returns the y below it
    const std::wstring& steady(Id id, const std::function<std::wstring()>& make);  // words that change now and then only

    std::vector<Hot>           hots_, made_;     // of the frame shown; of the one being drawn
    std::vector<Box>           clips_;
    Id                         hover_, grip_;    // under the mouse; held by it
    Id                         used_;            // clicked, and the mouse has not left it since: it needs no tooltip
    Hot                        gripHot_;         // the one that is held, as it was when it was pressed
    double                     hoverT_ = 0.0;
    Id                         wheelOver_;       // a touchpad's parts of a notch: over what, how much is left of them, since when
    double                     wheelRest_ = 0.0, wheelAt_ = 0.0;
    std::unique_ptr<Edit>      edit_;
    Menu                       menu_;
    std::map<Id, std::wstring> steady_;
    bool                       folded_[8] = {true};  // (all values)
    float                      dialLabel_ = 0.36f;   // of the panel's width: for the names of the values
    bool                       swallow_   = false;   // the key pressed has done its work: it is not to be typed too
    std::vector<Point>         scratch_;
    float                      thick_ = 1.0f;        // how much wider lines are drawn, in tiny pictures

    // ---- The bar, the shelf, the ready circuits (lab_panel.cpp) ----------------------------------------------------------
    void drawBar();
    void drawShelf();
    void drawGallery();
    void openSearch();
    void drawMiniature(const ckt::Sheet& s, const Box& r);
    ID2D1Bitmap1*        thumb(size_t example, float w, float h, bool make);
    std::vector<ckt::Is> tiles() const;          // what the shelf shows now
    Box                  bar_{}, shelf_{}, area_{}, scope_{}, side_{};
    int                  shelfGroup_ = ckt::gBasic;
    std::wstring         search_;
    float                shelfScroll_ = 0.0f, shelfMost_ = 0.0f;
    bool                 gallery_ = false, missing_ = false;  // missing_: pictures of ready circuits are still to be drawn
    float                galleryScroll_ = 0.0f, galleryMost_ = 0.0f;
    std::vector<ID2D1Bitmap1*> thumbs_;
    float                thumbKey_ = 0.0f;
    float                laidW_ = 0.0f, laidH_ = 0.0f;  // the window that layout() was done for
    bool                 laidFocus_ = false;
    float                codeShare_ = 0.36f;            // of the window's width, for a computer's program

    // ---- The sheet (lab_sheet.cpp) ---------------------------------------------------------------------------------------
    enum class Hold { None, Widget, Pan, Back, Choose, Move, Stretch, Wire, Press, Grab, Draw };  // Back: the scope's time; Grab: a pendulum's ball; Draw: with a camera's pen
    struct Under {  // what the mouse is over
        enum What { Nothing, Pin, Joint, Part, Wire } what = Nothing;
        int       id = 0, pin = -1, stretch = 0;
        ckt::Spot at;
        bool      operator==(const Under& o) const { return what == o.what && id == o.id && pin == o.pin && stretch == o.stretch && at == o.at; }
    };
    struct Carried {  // a new part at the mouse
        bool      on = false, dragged = false, placed = false;  // dragged: from the shelf, with the button held
        ckt::Part part;
    };
    struct Pulled {  // a wire being drawn
        bool                   on = false, clicking = false;  // clicking: it follows the mouse from click to click
        std::vector<ckt::Spot> set, way;                     // up to the last corner that was set; from there to the mouse
        std::unique_ptr<ckt::Router> router;
    };
    struct Tag {  // where a part's name and value stand, or a net's voltage (in DIPs at 100 %)
        Point name{}, value{};
        int   side = 0;  // -1: they end there; 0: centred; 1: they begin there
        int   net  = 0;
        bool  on   = false, two = false, over = false;  // two: the value takes two lines; over: something runs behind them
    };
    struct Level {  // of a net: what the eye sees of a voltage that may change its sign many times a second
        double above = 0.0, below = 0.0;  // V: the mean of what is above ground, and of what is below it
    };
    struct Flow {  // of the dots on a wire
        float amps = 0.0f, at = 0.0f;
    };
    Point     toSheet(float x, float y) const;   // in steps of the grid
    Point     toWindow(float x, float y) const;
    ckt::Spot spotAt(float x, float y) const;
    void      fit(bool all = true, bool now = false);  // shows the whole circuit (or what is picked); now: at once, instead of gliding there
    void      glide(double dt);
    ckt::Rect drawn(bool all);                   // what is taken up by the parts, their names and the wires
    void      zoom(float x, float y, float factor);
    void      tellJoined(const ckt::Sheet& was);  // after something was moved: which nets have become one
    void      show(int part);                    // moves the sheet if the part is out of sight
    void      reveal();                          // the same for what is picked, when it has just been added
    bool      roomForOne();                      // says so if the sheet is full
    void      putText(TextEdit& to);             // the clipboard's
    Under     under(float x, float y) const;
    void      pick(int id, bool more);
    void      erasePicked();
    void      turnPicked(int quarters);
    void      mirrorPicked();
    void      nudge(int dx, int dy);
    void      twin();                            // the same once more
    void      carry(ckt::Is is, bool dragged);
    void      place(float x, float y);           // puts down what is carried
    void      moveCarried(float x, float y);
    void      beginWire(ckt::Spot at);
    void      leadWire(float x, float y);
    void      cornerWire();                      // a click while a wire is drawn
    void      endWire();
    bool      drop();                            // Esc: lets go of whatever is under way; false: there was nothing
    void      sheetDown(float x, float y, bool twice);
    void      sheetMove(float x, float y);
    void      sheetUp(float x, float y);
    void      partMenu(float x, float y);
    void      flick(int part);                   // turns a switch over
    void      turnValue(int part, double notches, bool fine);  // its main value
    const ckt::Part* onlyPart() const;           // the one that is picked, if it is one alone
    int       livePart(int id) const { return live_.sheet().part(id); }
    int       liveWire(int id) const { return live_.sheet().wire(id); }
    double    seenVolts(int net) const;
    Colour    voltColour(const Level& v, float strength = 1.0f) const;
    Colour    netColour(int net) const;
    Colour    pinColour(const ckt::Part& p, int pin) const;
    void      drawSheet();
    void      drawGrid();
    void      drawWires();
    void      drawDots(double dt);
    void      drawParts();
    void      drawTags();                        // the parts' names and values
    void      placeTags();
    int       tagsKey() const { return 4 * version_ + (showNumbers_ ? 1 : 0) + (american_ ? 2 : 0); }  // what their places depend on
    void      drawPicked();
    void      drawPulled();
    void      drawSheetTip();
    void      drawLegend();
    void      drawTools();
    void      drawMistake();                     // why the simulation cannot go on
    void      readField();                       // the magnetic field of the currents
    void      drawField();
    std::wstring tagText(const ckt::Part& p, int live);
    void      look();                            // the nets of the sheet as it is drawn now
    std::wstring underText(const Under& u);
    std::wstring hintText(const Under& u) const;
    static int   mainField(const ckt::Part& p);  // the value that Shift and the wheel turn; -1: none

    struct View {
        float zoom = 1.0f, panX = 0.0f, panY = 0.0f;
    };
    float              zoom_ = 1.0f, panX_ = 0.0f, panY_ = 0.0f;  // the window's place of (0, 0), from the sheet's corner
    bool               fitted_ = true;                            // it shows the whole circuit until it is moved by hand
    bool               glides_ = false;                           // on its way to
    View               goal_;
    Hold               hold_ = Hold::None;
    int                holdButton_ = 0;
    bool               pressTwice_ = false;
    float              pressX_ = 0.0f, pressY_ = 0.0f, panX0_ = 0.0f, panY0_ = 0.0f;
    bool               moved_ = false;
    Under              under_, pressed_;
    ckt::Sheet         was_;                                      // the sheet as a movement began
    int                movedX_ = 0, movedY_ = 0;
    std::set<int>      pickedWas_;
    Carried            carried_;
    Pulled             pulled_;
    ckt::Nets          nets_;                                     // of the sheet as it is drawn
    std::vector<Tag>   tags_, netTags_;                           // by part; of the nets
    std::vector<std::vector<ckt::Rect>> tagsAt_;                  // what the words of each part take up
    std::vector<ckt::Rect> netTagsAt_;
    int                tagsFor_ = -1;
    double             top_ = 1.0, topAge_ = 0.0;                // ... and how long it has not been reached (s)
    std::map<int, Flow> flows_;                                   // by the wire's id
    double             strongest_ = 0.0, strongestAge_ = 0.0;     // A: of the wires' currents, in the same way
    // The top of a scale: up at once; down only when it has not been reached for a while, so that pauses between pulses
    // do not change it.
    void               follow(double& top, double& age, double most, double dt) const;
    std::vector<Level> netShown_;                                 // smoothed, so that nothing flickers
    std::map<int, float> stress_;                                 // by part: how near it is to its limits (1: at one)
    std::map<int, float> shafts_;                                 // by part: where a motor's shaft is
    std::map<int, std::vector<Point>> trails_;                    // by part: where a pendulum's lower ball has been, the oldest first (steps from its middle)
    struct Held {                                                 // what the mouse holds: a pendulum's ball, a key, a knob, a stick
        int    part = 0, ball = 0;
        Point  to{};
        double angle = 0.0, turned = 0.0, clicks = 0.0;           // of a knob: where the mouse is round it, how far it came, and how it was before
    } held_;
    int  ballAt(float x, float y, const ckt::Part& p) const;      // under the mouse: 1, 2, or 0
    void pullBall(float x, float y);
    static constexpr int kPushes = 100;                           // what gripAt() says of a place where the hand only presses
    int          gripAt(float x, float y, const ckt::Part& p) const;
    double       knobAngle(float x, float y, const ckt::Part& p) const;
    void         takeGrip(float x, float y, const ckt::Part& p, int grip);
    void         pullGrip(float x, float y);
    static Point seenFrom(const ckt::Part& p, const Point& onSheet);
    double             legendVolts_ = 1.0, legendField_ = 1e-6;
    float              toolsEnd_ = 0.0f;  // how far the row of tools at the sheet's foot reaches
    double             lastDots_ = 0.0;
    bool               showVolts_ = true, showDots_ = true, showNumbers_ = false, showField_ = false, american_ = false;
    struct FieldMap {
        int                version = 0;
        double             x0 = 0.0, y0 = 0.0, cell = 1.0;        // in steps
        double             edge = 8.0;                            // how far it reaches beyond the circuit
        int                w = 0, h = 0, next = 0;                // next: the stretch whose share is worked out next
        struct Stretch {
            int   wire, part, pin;                                // whose current it is: a wire's, or into a part's pin
            float x0, y0, x1, y1;
        };
        std::vector<Stretch> stretches;
        std::vector<float>   share;                               // T for 1 A: by stretch, then by place
        std::vector<float>   sum;
        double               top = 1e-6;                          // T: the strongest colour
        ID2D1Bitmap*         bitmap = nullptr;
        std::vector<uint32_t> pixels;
    } field_;

public:
    void discard();  // what the graphics card holds
    ~Lab() { discard(); }

private:
    // ---- Symbols (lab_symbols.cpp) ---------------------------------------------------------------------------------------
    struct Pen;      // draws in a part's own coordinates, as it lies on the sheet
    void drawSymbol(const ckt::Part& p, int live, float alpha, const Colour* only = nullptr, bool tiny = false);  // live: its place in the running circuit, or -1
    void drawBoard(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny);
    void drawModule(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny);
    void drawControl(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny);  // (lab_controls.cpp)
    void drawCard(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny, uint32_t mask);  // a small board with its pins and their names
    void drawKit(const Pen& pen, const ckt::Part& p, const ckt::Device* d, bool on, float alpha);
    void drawPendulum(const Pen& pen, const ckt::Part& p, const ckt::Device* d, bool on, float alpha);
    static void ballsOf(const ckt::Part& p, const ckt::Device* d, Point (&ball)[2]);  // in steps from its middle
    void drawScreen(const Pen& pen, const ckt::Part& p, const ckt::Screen& s, float x0, float y0, float x1, float y1, float alpha);
    struct Shown {  // what a display shows, as the graphics card has it
        ID2D1Bitmap* bitmap = nullptr;
        int          cell = 0, picture = -1, look = -1, version = 0;  // pixels to a dot; which picture, and in which light
        int          frame = 0;                                       // when it was needed last
    };
    std::map<int, Shown> screens_;               // by the part's id
    std::vector<uint32_t> pixels_;
    int       screenCount_ = 0, screenFrame_ = 0;
    struct Chatter {  // the light of a module that a computer talks to
        double told = -1.0, until = 0.0;
    };
    std::map<int, Chatter> chatter_;             // by the part's id
    bool keepPicture(Shown& q, const ckt::Picture& p);

    // ---- Memory cards (lab_cards.cpp) ------------------------------------------------------------------------------------
    struct OnCard {  // a file on a card, or a folder
        std::string   path, alias;                         // alias: as an Arduino's SD library finds it
        bool          folder = false, own = false;         // own: the circuit has it, just as it is there
        int           deep = 0, many = 0;                  // in so many folders; how many files are in it
        std::uint32_t size = 0;
    };
    struct CardSeen {  // what was on a card when the panel looked last
        int                 part = 0;
        const void*         store = nullptr;
        unsigned            changes = 0, version = 0;
        double              at = 0.0, rest = 0.0;          // s: when that was; so long it does not look again
        ckt::Files          files;
        std::vector<OnCard> all;                           // folder by folder, each in the order of the names
        bool                legible = true;
        size_t              count = 0;                     // files
        double              bytes = 0.0;
        std::string         open, text;                    // the one that is open, if a program has written it
    };
    void  drawMemoryCard(const Pen& pen, const ckt::Part& p, const ckt::Device* d, bool on, float alpha);
    bool  cardAt(float x, float y, const ckt::Part& p, bool known) const;  // a click there takes it out, or puts it in; known: its module is picked
    void  swapCard(int part);                                      // takes it out, or puts it in
    const CardSeen& onCard(const ckt::Part& p, int live);
    bool  showsCard(const ckt::Part& p) const { return p.is == ckt::Is::SdCard && codeFor_ == p.id && !(codeFile_.empty() && writtenFile_.empty()); }
    void  drawCardFiles(const ckt::Part& p, int live, float& y);   // the list
    void  drawCardFile(const ckt::Part& p, int live, float& y);    // the one that is open
    bool  drawCardPicture(const Box& r, const std::string& name, const std::string& bytes, unsigned changes);  // false: it is none
    void  openOnCard(const OnCard& f);
    void  newOnCard(int id);
    void  removeFromCard(int id, const std::string& path);
    void  keepFromCard(int id);                                    // all that programs have written there
    bool  putOnCard(int id, const std::vector<std::wstring>& paths);
    CardSeen              cardSeen_;
    std::set<std::string> cardOpen_;                               // the folders whose files are listed
    double                cardLands_ = 0.0;                        // when the card gets what is being written in the editor; 0: it has it
    Shown                 cardPicture_;
    std::string           cardPictureOf_;
    ckt::Picture          cardImage_;
    std::pair<int, int>   cardSize_;
    bool                  known_ = false;                          // the part under the mouse was picked before its button went down

    // ---- The wireless network (lab_wifi.cpp) -----------------------------------------------------------------------------
    void         drawRouter(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny);
    void         drawAirSign(const Point& at, float r, int bars, const Colour& on, const Colour& off, float width, int turn = 0);
    void         drawCell(const ckt::Part& p, float& y);             // of a router: its network's name and password
    void         drawNet(const ckt::Part& p, float& y);              // ... and who is in it
    void         drawWifi(const ckt::Part& p, int live, float& y);   // the tab of a board
    void         drawGuests(int cell, int but, float& y);
    void         drawSayings(int only, int cell, float& y);
    void         drawFlights();
    void         landAll();                      // nothing is on its way any more: another circuit, or time begins anew
    void         browse(int id);                 // the page of a board, in this computer's browser
    void         drawBrowser();
    bool         seatOf(int station, Point& at) const;  // where the dots begin and end, on the sheet
    std::function<void(const std::wstring&)> opens_;  // what opens an address; none: Windows does
    bool         speaks(int id);                 // it does at the moment, for the light
    std::wstring airName(int id) const;          // of a station: that of its part
    std::wstring airText(const ckt::Part& p) const;  // how it is with its network, in one line; empty: it has none
    Point        antennaOf(const ckt::Part& p) const;
    static float signY(ckt::Is board);           // where the sign for its radio is (lab_symbols.cpp)
    struct Flight {                              // of something that was said: a dot
        int    from = 0, over = 0, to = 0;       // parts; over: the router on its way, or 0
        double since = 0.0;
        bool   lost = false, all = false;        // nobody answers; it is for everybody
    };
    std::vector<Flight>                   flights_;
    double                                flownTill_ = -1.0;  // s, simulated: what was said till then has flown
    std::map<std::pair<int, int>, double> flightAt_;          // when the last one began, by who speaks to whom
    std::map<int, double>                 spoken_;            // until when the lights of the parts are on
    std::vector<ckt::Saying>              heard_;             // what the list shows, the newest first
    int                                   heardFor_ = 0;

    // ---- Cameras, and the pictures that programs show (lab_camera.cpp) ---------------------------------------------------
    void drawCamera(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny);
    void drawCameraTools();
    bool paperAt(float x, float y, const ckt::Part& p, float& u, float& v) const;  // on the sheet before a camera: in thousandths of its height, from its middle
    bool paperUnder(float x, float y) const;     // a pen would draw here
    bool beginStroke(float x, float y, const ckt::Part& p);
    void goOnStroke(float x, float y);
    void clearPaper(int id);
    static bool matters(const ckt::Part& p, const ckt::Field& f);
    void drawCameraButtons(const ckt::Part& p, float& y);  // beside its values
    static bool isPicture(const std::wstring& path);  // by its name
    int  cameraFor() const;                      // the id of the one that a picture is meant for, or 0
    void loadPicture(int id);
    bool loadPicture(int id, const std::wstring& path);
    struct Drawn {                               // the line that is being drawn
        int         part = 0;
        std::string was;                         // what was drawn before
        ckt::Stroke stroke;
    } drawn_;
    struct Opened {                              // a window that a program has opened
        int               key = 0, part = 0;     // whose program it is
        std::string       title;
        float             x = 0.0f, y = 0.0f, wide = 0.0f, high = 0.0f;
        bool              moved = false, sized = false;  // by somebody; it has been as wide as its picture wants it
        Box               picture{};             // where that is
        float             right = 0.0f, bottom = 0.0f;  // where the sheet ended when it got its place
        const ckt::Shown* shown = nullptr;       // (while they are drawn)
        Shown             is;
        int               frame = 0;
    };
    static constexpr float kTitle = 25.0f;     // how high their titles are
    void          drawOpened();
    void          place(Opened& n) const;
    bool          openedKey(WPARAM key);
    ckt::Windows* openedWindows() const;           // of the program that gets the keys
    ckt::Windows* windowsOf(int part) const;
    void          touch(int key, int what, float x, float y, int notches = 0);  // the mouse, for a program that wants to know
    std::vector<Opened> opened_;                   // the one in front last
    int   openedFocus_ = 0, openedCount_ = 0, openedFrame_ = 0;
    Point openedAt_{};                             // where it was taken
    void drawTile(ckt::Is is, const Box& r);
    void ribbon(const std::vector<Point>& way, float alpha);
    void words(const std::wstring& s, float x, float y, FontId font, const Colour& c, int side);  // side: -1 ends at x, 0 centred, 1 begins

    // ---- What is picked (lab_side.cpp) -----------------------------------------------------------------------------------
    static constexpr float kGutter = 36.0f;      // of the program: for the numbers of its lines
    void drawSide();
    void drawScrolled(float& y, const std::function<void(const Box&)>& paint);
    void drawHead(const ckt::Part& p, float& y);
    void drawPart(const ckt::Part& p, float& y);
    void drawWireInfo(const ckt::Wire& w, float& y);
    void drawMany(float& y);
    void drawCircuit(float& y);                  // nothing is picked: the circuit as a whole
    void drawFinding(int i, float& y);
    void drawReadings(const ckt::Part& p, int live, float& y);
    void drawLimits(int live, float& y);
    void drawFields(const ckt::Part& p, float& y);
    void drawChoice(const ckt::Part& p, int field, float& y);
    void drawBands(const ckt::Part& p, float& y);
    void drawTraces(const ckt::Part& p, float& y);
    void drawProgram(const ckt::Part& p, int live, float& y);
    void drawCode(const Box& r, const ckt::Part& p, int live);
    void drawConsole(const Box& r, const ckt::Part& p, int live);
    void drawPins(const ckt::Part& p, int live, float& y);
    void drawBuses(const ckt::Part& p, int live, float& y);  // (lab_modules.cpp)
    void drawBoardTabs(const ckt::Part& p, float& y);
    static double toSlider(const ckt::Field& f, double v);        // 0 to 1
    static double fromSlider(const ckt::Field& f, double u);
    static double turned(const ckt::Field& f, double was, double notches, bool fine, bool sold);  // by the wheel
    static bool   typedValue(const ckt::Field& f, const std::wstring& t, double& v);
    static bool   soldInSteps(const ckt::Part& p, int field);     // a value that parts are sold with: 4.7 k, 5.1 k, 5.6 k
    void setField(int id, int field, double v);
    void setModel(int id, const std::string& name);
    void setTrace(int id, int what);
    void mend(const ckt::Finding& f);
    // How a program comes into being (lab_programs.cpp)
    void runProgram(int id, bool agreed = true);  // agreed: somebody has pressed "Run", and so wants it to run where it is to run
    void machineCode(int id, bool on);           // what a compiler makes of the sketch is to run, or the sketch itself
    void realPython(int id, bool on);            // this computer's own Python runs it, or the lab's
    bool asks(const ckt::Part& p) const;         // it waits until somebody allows that
    void build(const ckt::Part& p, bool turnsOn);
    void built();                                // what is ready by now
    void bringCode();
    bool openProgram(const std::wstring& path, bool whole = false);  // whole: with all that is in its folder
    bool openFolder(const std::wstring& path);
    float drawFiles(const ckt::Part& p, float& y);  // the program, and what lies beside it on the computer; returns where the last row ends
    void drawData(const Box& r, const std::string& name, const std::string& bytes);  // of a file that is no text
    void drawLines(const Box& r, const std::string& name, const std::string& bytes, unsigned changes);  // of one that is, to be read only
    void saveWritten(const std::string& name, const std::string& bytes);
    std::vector<std::wstring> askFiles(const wchar_t* title);
    void addFile(int id);
    bool addFile(int id, const std::wstring& path);
    void showFile(const std::string& name, int row = -1);  // in the editor; "": the program itself
    std::string openTabs_;                       // the folder whose files have tabs of their own
    void  drawWritten(const Box& r, const ckt::Part& p, const std::string& name, const std::string& bytes, unsigned changes);  // a file that the program has written
    const std::string* shownFile(const ckt::Part& p) const { return codeFor_ == p.id && !codeFile_.empty() ? p.files.find(codeFile_) : nullptr; }
    struct Refused {                             // what the compiler said of a sketch that it did not translate
        std::string  text;
        std::wstring why;
        int          line = 0;
    };
    std::map<int, Refused>             refused_;  // by the part's id
    std::map<std::string, std::string> codes_;    // machine code, by what it was made of: its first line
    SketchBuilder                      builder_;
    void watchCode();                            // the editor has the program of the computer that is picked
    bool codeKey(WPARAM key, bool shift, bool ctrl);
    void codeChanged();
    void showCaret();
    void sendLine();
    bool consoleKey(WPARAM k, bool ctrl);        // the keys that mean something else in a terminal
    std::vector<std::pair<std::wstring, std::wstring>> seenOf(const ckt::Part& p, int live) const;  // what else there is to tell: a speed, a temperature
    std::wstring seenText(const ckt::Part& p, int live) const;
    float    sideScroll_ = 0.0f, sideMost_ = 0.0f, sideX_ = 0.0f, sideW_ = 0.0f;  // (where it begins and how wide it is, without its margins)
    int      sideFor_ = -1;                      // the part that it was last scrolled for
    int      boardTab_ = 0;                      // 0: the program, 1: the pins, 2: its values, 3: its buses, 4: its neural networks, 5: its radio
    std::vector<ckt::Spoken> said_;              // what the list of conversations shows, the newest first
    int      saidFor_ = 0;
    double   saidRate_ = 0.0;                    // how many there are in a second
    TextEdit code_;
    int      codeFor_ = 0;                       // whose program it is
    std::string codeFile_;                       // which of the files beside it; "": the program itself
    std::string writtenFile_;                    // or one that the program itself has written; "": none
    float       writtenScroll_ = 0.0f, writtenSide_ = 0.0f;  // counted from its end, which stays in sight
    std::vector<size_t> writtenLines_;           // where its lines begin
    std::pair<std::string, unsigned> writtenSeen_;
    std::string codeWas_;                        // as the sheet has it
    unsigned codeVersion_ = 0;
    bool     codeFocus_ = false;
    float    codeScroll_ = 0.0f, codeSide_ = 0.0f, consoleScroll_ = 0.0f;
    float    consoleH_ = 150.0f;
    Box      codeAt_{};
    double   caretSince_ = 0.0;
    std::vector<std::vector<ckt::Ink>> codeInks_;
    int      codeWide_ = 0;                      // characters in its longest line
    std::vector<std::wstring> consoleLines_;     // what was printed, broken into lines
    int      consoleFor_ = 0;
    long long consoleSeen_ = 0;
    size_t   consoleWide_ = 0;
    int      consoleRows_ = 0;                   // so many lines of it are in sight: a Raspberry Pi's terminal is as large as that
    std::vector<std::wstring> consoleTyped_;     // the lines that were typed there: the arrows up and down bring them back
    size_t   consoleBack_ = 0;                   // which of them is shown, counted from the newest; 0: none

    // ---- Neural networks (lab_network.cpp) -------------------------------------------------------------------------------
    struct Net;                                  // one, as it is drawn
    using Minds = std::vector<std::shared_ptr<ckt::Mind>>;
    static bool isNetwork(const std::string& name);  // a file that has one, by its name
    Minds networksOf(const ckt::Part& p, int live);  // that the program has loaded, and those that lie beside it
    std::shared_ptr<ckt::Mind> networkIn(const ckt::Part& p, const std::string& name, const std::shared_ptr<const std::string>& bytes);
    void  drawNetworks(const ckt::Part& p, int live, const Box& r, float& y);
    void  drawNetwork(const std::shared_ptr<ckt::Mind>& mind, const ckt::Part& p, const Box& r, float x, float w, float& y, float scrolled);  // r: what is in sight
    bool  drawNetworkFile(const Box& r, const ckt::Part& p, int live);  // the one that is open beside the program; false: it cannot be read
    void  dropNetworks();
    static void leaveNetwork(ckt::Mind& m);      // nobody looks at it any more
    std::shared_ptr<Net>     net_;
    std::string              netName_;           // the one that was chosen
    std::weak_ptr<ckt::Mind> netSeen_;           // the one that is in sight
    std::map<std::shared_ptr<const std::string>, std::pair<std::shared_ptr<ckt::Mind>, std::wstring>> networks_;  // of files that were looked at: or why they cannot be read
    float                    netScroll_ = 0.0f, netMost_ = 0.0f;  // of the open file
    std::string              netFile_;

    // ---- The instruments (lab_scope.cpp) ---------------------------------------------------------------------------------
    enum Tab { tScope, tSpectrum, tBode, tSweep, tNoise, kTabs };
    struct Axis {  // from a value to its place
        double lo = 0.0, hi = 1.0;
        bool   log = false;
        float  a = 0.0f, b = 1.0f;
        bool   angle = false;  // in degrees: its marks are at quarters and eighths of a turn
        float  at(double v) const;
        double of(float p) const;
    };
    struct Range {  // of a pane; it grows at once and shrinks slowly
        double lo = -1.0, hi = 1.0, calm = 0.0;
        bool   set = false;
    };
    void     drawInstruments();
    void     drawTabTools(float right, float left);
    static float listWidth(float W, float share, float most);
    void     drawScope(const Box& r);
    void     drawXY(const Box& r);
    void     drawChart(const Box& r);
    void     drawTrace(const Axis& x, const Axis& y, int place, double t0, double t1, const Colour& c);
    void     drawTraceList(const Box& r, const std::vector<int>& places, double t0, double t1, double when, double shown);  // when: at the crosshair, or -1
    void     scopeTimes(double& t0, double& t1);  // what the scope shows
    void     compute();                           // the analysis that the tab shows, if the circuit has changed
    void     axisX(const Box& r, const Axis& x, const char* unit, bool numbers);
    void     axisY(const Box& r, const Axis& y, const char* unit);
    std::vector<double> marks(const Axis& a, int most) const;
    Colour   traceColour(int place) const;
    int      sourceOf() const;                   // the part whose signal the frequency response follows
    void     sweepMenu(const Box& by);
    void     sweepBand(int part, int field, double& lo, double& hi, bool& log) const;
    std::wstring sweepName(int part, int field) const;
    bool     sweepOf(int& part, int& field) const;  // what the sheet's option names
    void     readRange(Range& r, double lo, double hi, bool zero, const char* unit, double beside = 0.0);
    static double noughted(double v, const char* unit, double scale);  // 0 instead of what is nothing beside the scale of what is shown
    int      noiseAt() const;                    // the part whose noise is measured, or 0 for the loudest
    void     showPart(int id) { show(sheet_.part(id)); }
    float    scopeShare_ = 0.30f;                // of the window's height
    bool     scopeOpen_ = true;
    int      tab_ = tScope;
    static constexpr int kPanes = 3 + ckt::Record::kMost;
    Range    ranges_[kPanes], xyRanges_[2];      // V, A, W, or stacked: a pane for each trace; across and up
    bool     tight_[kPanes] = {};                // closely around the traces, instead of from zero
    int                nameAt_[kPanes] = {};                      // where the name of a limit stands: the first of four places that no trace runs through
    bool     xy_ = false, apart_ = false;        // the traces against the first one; each in a pane of its own
    bool     trigger_ = true, still_ = false;    // a wave may stand still; it does now
    double   markA_ = -1.0, markB_ = -1.0, markFrom_ = 0.0;  // a stretch of time that is measured
    bool     markStill_ = false;                 // it is counted from the scope's left edge
    double   heldEnd_ = -1.0, heldFrom_ = 0.0;   // s: up to when the scope looks back; -1: up to now
    ckt::Chart chart_;
    int      chartTab_ = -1, chartVersion_ = -1;
    double   chartAt_ = 0.0;                     // when to work it out
    std::string chartFor_;                       // with which settings
    double   noiseTotal_ = 0.0;
    std::vector<ckt::Share> shares_;

    // ---- Kept pictures (see RetainedLayer) -------------------------------------------------------------------------------
    // The sheet and the panels are drawn again only when something in them has changed; what moves all the time (the dots,
    // the shafts of motors, the traces, the clock) goes over them. The sheet's colours drift as long as time goes on: its
    // picture is made again twenty times a second, but at once when the mouse or a key does something.
    struct Mark {  // a dot; or a line to it from its other end
        Point  at, from;
        float  r = 0.0f, width = 0.0f;
        Colour c{};
    };
    void              kept(RetainedLayer& l, const Box& r, void (Lab::*paint)(), double hold = 0.0);
    void              dot(const Point& p, float r, const Colour& c);  // (steps' points) if nothing lies over it
    std::vector<Box>  covers_;                                       // what lies over the wires, in the window
    std::vector<Mark> marks_;                                        // on the shafts of motors and servos
    double            touchedAt_ = 0.0;                              // when the mouse moved last
    Point             touched_{};

    // ---- Drawing: the program's own means --------------------------------------------------------------------------------
    void  fill(const Box& r, const Colour& c) { a_.fillRect(r, c); }
    void  round(const Box& r, float radius, const Colour& c) { a_.fillRound(r, radius, c); }
    void  edge(const Box& r, float radius, const Colour& c, float width = 1.0f) { a_.strokeRound(r, radius, c, width); }
    void  stroke(float x0, float y0, float x1, float y1, const Colour& c, float width = 1.0f) { a_.line({x0, y0}, {x1, y1}, c, width); }
    void  write(const std::wstring& s, const Box& r, FontId f, const Colour& c) { a_.text(s, r, f, c); }
    float widthOf(const std::wstring& s, FontId f) { return a_.textWidth(s, f); }
    std::wstring cut(const std::wstring& s, float width, FontId f);  // with an ellipsis if it is too long
    static Box   boxOf(float x, float y, float w, float h) { return {x, y, x + w, y + h}; }
    static bool  inside(const Box& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
};

std::wstring labValue(double v, const char* unit, int digits = 3, bool trim = false);  // "4.7 kΩ"
inline bool  isCard(ckt::Is is) { return ckt::isBoard(is) || ckt::isModule(is) || ckt::isControl(is) || is == ckt::Is::Camera || is == ckt::Is::Router; }  // drawn as the board that it is, in its colours
std::wstring clipboardText(HWND window);
bool         endsWith(const std::wstring& path, const wchar_t* end);  // whichever letters are capitals
bool         readFile(const std::wstring& path, std::string& bytes);  // (64 MB of it at most)
bool         gather(const std::wstring& folder, const std::string& front, ckt::Files& to, size_t most, bool raw = false, int deep = 0);  // all that is in it; raw: byte for byte. false: that is too much
std::wstring sizeText(size_t n);                                      // "1.24 KB"
bool         writeFile(const std::wstring& path, const std::string& bytes);
bool         setClipboardText(HWND window, const std::wstring& t);

}  // namespace dpapp
