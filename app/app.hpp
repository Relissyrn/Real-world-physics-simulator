// app/app.hpp - the simulator's application: its state, and what each part (app/*.cpp) does.
#pragma once
#include "common.hpp"

namespace dpapp {

class Lab;  // lab.hpp

std::wstring setupsFolder();                // Documents\Double Pendulum
std::wstring settingsFolder(bool create);   // where the settings are
extern std::wstring gSettingsHome;          // another folder for them: the checks leave the user's alone

// =============================================================================================
class App {
    friend struct AppChecks;  // app_tests.cpp
    friend class Lab;
public:
    App();
    ~App();
    App(const App&)            = delete;
    App& operator=(const App&) = delete;

    bool init(HINSTANCE instance, int showCmd, const std::wstring& policyFile);
    void frame();
    void idle();

private:
    // window and graphics
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    bool    createDeviceIndependentResources();
    HRESULT createDeviceResources();
    HRESULT createTarget();
    void    discardDeviceResources();
    void    onResize();
    void    computeLayout();
    void    render(double dt);
    void    present(const std::function<void()>& content);
    bool    animating() const;

    // drawing primitives
    void  fillRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c);
    void  strokeRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c);
    void  clip(const D2D1_RECT_F& r);  // to r, axis-aligned, until unclip
    void  unclip();
    void  fillRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c);
    void  strokeRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c, float width = 1.0f);
    void  line(D2D1_POINT_2F a, D2D1_POINT_2F b, const D2D1_COLOR_F& c, float width = 1.0f, ID2D1StrokeStyle* style = nullptr);
    void  disc(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c);
    void  circle(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c, float width = 1.0f, ID2D1StrokeStyle* style = nullptr);
    void  polyline(const std::vector<D2D1_POINT_2F>& pts, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style);
    void  polygon(const D2D1_POINT_2F* pts, UINT32 n, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& edge, float width = 1.0f);
    void  text(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c);
    void  image(ID2D1Bitmap* b, const D2D1_RECT_F& r, int version, float alpha = 1.0f);  // version: another one whenever its contents have changed
    float textWidth(const std::wstring& s, FontId f);
    const TextEntry* shapedText(const std::wstring& s, FontId f);
    void  trimTextCache(bool all);

    void  shadowText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c);
    float infoText(const std::wstring& s, float x, float y, float right, float lineHeight, FontId f, const D2D1_COLOR_F& c);
    std::vector<std::wstring> wrapText(const std::wstring& s, float width, FontId f);

    // retained drawing (see RetainedLayer)
    void        beginLayer(RetainedLayer& l, const D2D1_RECT_F& area, float slack = 0.0f, double hold = 0.0);
    void        endLayer(RetainedLayer& l);
    DrawCall*   recordCall(DrawCall::Kind kind);
    void        commitCall();
    void        play(const DrawCall& d);
    void        liveText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c);
    bool        prepareRetained();

    // the charts' curves, kept tessellated in stretches (see CurveChunk)
    ID2D1GeometryRealization* realize(const std::vector<D2D1_POINT_2F>& pts, const std::vector<size_t>& figures, float width,
                                      ID2D1StrokeStyle* style);
    ID2D1StrokeStyle*         dashAt(float phase);
    float                     energyDashPhase(double t, float pw) const;
    void                      makeEnergyCurves(uint64_t from, uint64_t to, float pw, float ph);
    CurveChunk                makePhaseChunk(uint64_t number, const D2D1_RECT_F& plot);
    bool        keepEnergyCurves(const D2D1_RECT_F& plot, size_t first, size_t last, uint64_t& from, uint64_t& to);
    bool        keepPhaseChunks(const D2D1_RECT_F& plot, size_t first, size_t last, size_t& from, size_t& to);
    static void releaseChunk(CurveChunk& c);
    static void releaseChunks(std::vector<CurveChunk>& chunks);

    // 3D view (Direct3D, viewport3d.hpp), with Blender's turntable navigation
    struct View {
        float   yaw = 0.0f, pitch = 0.0f, dist = 1.0f;
        v3d::V3 target;
    };
    enum class Nav { None, Orbit, Pan, Zoom };
    void         updateCamera(double dt);
    static bool  sameView(const View& a, const View& b);
    bool         viewMoving() const;
    v3d::Camera  cameraFor(const View& v) const;
    void         frameGoal();
    void         frameAll();
    void         cameraView();
    void         snapView(int axisView);
    float        lowestPitch() const;
    void         orbit(float dx, float dy);
    void         orbitStep(float yaw, float pitch);
    void         pan(float dx, float dy);
    void         zoomBy(float factor, bool smooth);
    void         setOrtho(bool on);
    std::wstring viewName() const;
    void         easeView(double dt);
    v3d::FrameInputs worldLight() const;
    void         worldGrid(v3d::FrameInputs& in) const;
    bool         drawWorld();
    void         queueTorque(v3d::V3 c, float radiusDips, double toward, double u, uint32_t color);
    void         queueArrow(v3d::V3 from, v3d::V3 vec, uint32_t color);

    // 2D overlays on the 3D view
    void          drawCanvas();
    void          drawCursor3D();
    void          drawGizmo();
    D2D1_POINT_2F gizmoCentre() const;
    D2D1_POINT_2F gizmoButton(int i) const;
    void          gizmoBalls(GizmoBall out[6]) const;
    int           hitGizmo(float x, float y) const;
    void          drawCanvasInfo();
    void          drawViewName(float x, float& y, float right);
    void          drawBadge(std::wstring label, const std::wstring& brief, uint32_t color);
    void          drawPill(const D2D1_RECT_F& b, const std::wstring& label, uint32_t color);
    void          drawRenderError(float below);
    void  drawEnergyChart(const D2D1_RECT_F& r);
    void  drawPhasePlot(const D2D1_RECT_F& r);
    void  drawPanel();
    void  drawRunPanel(float& y);
    void  drawGifLink(float& right, float y);
    void  drawSection(const wchar_t* title, float& y);
    // A heading that folds its section away (which: 0 motion, 1 energy, 2 parameters); folded, a
    // summary shows on it instead. Returns whether the section shows.
    bool  drawFoldable(int which, const wchar_t* title, float& y);
    bool  folded_[3]  = {false, true, false};  // energy: the chart's legend shows its energies already
    bool  relayout_   = false;                 // the panel's height changed: draw once more at its new scale
    float foldedH_[3] = {106.0f, 116.0f, 316.0f};  // each section's height when last shown open
    float panelFullH_ = 890.0f;                    // the panel's height with every section open
    void  drawSlider(int id, float y);
    void  drawButton(int id, const D2D1_RECT_F& r, const std::wstring& label, bool active);
    void  drawHelp();
    void  drawBanner(const std::wstring& title, const std::wstring& detail, uint32_t color, float below);

    // simulation control
    void         loadPreset(int index);
    void         restart(const dp::State& s);
    void         advance(double realDt);
    void         singleStep(double seconds);
    bool         stepOnce();
    void         record(bool force);
    bool         poseAt(double t, double& th1, double& th2) const;
    void         clearHistory();

    // rewind
    void         snapshot();
    void         load(const Snapshot& s);
    void         seek(double t);
    void         stepBack(double seconds);
    void         goLive();
    void         runChanged();
    double       chartEnd() const;
    double       chartWindow() const { return benchOpen_ ? kScopeWindow : kEnergyWindow; }  // s, from edge to edge
    D2D1_RECT_F  chartPlot() const { return benchOpen_ ? scopePlot() : energyPlot(energyRect_); }
    double       chartTimeAt(float x) const;
    bool         overChart(float x, float y) const;
    void         beginScrub(float x);
    void         scrubTo(float x);
    void         endScrub();
    void         scrollScrub(double dt);
    double       paramValue(int id) const;
    double       presetValue(int id) const;
    void         setParamValue(int id, double v);
    std::wstring paramText(int id) const;
    bool         isModified() const;

    // typing a slider's value (click it), and the tooltips
    int  nextSlider(int id, int step) const;  // among those shown
    void beginTyping(int id);
    bool endTyping(bool apply);  // false: what was typed is no value (typing goes on)
    void typingKey(WPARAM key);
    void typingChar(wchar_t c);
    int  hitValue(D2D1_POINT_2F q) const;
    void drawTyping(int id);
    void drawTooltip();
    std::wstring setupName() const;

    // The ball drop (D; app/drop.cpp and app/drop_charts.cpp): eight balls of different elastic force fall on
    // perfectly smooth asphalt in place of the pendulum, which waits as it is. Each drop is worked out to its end
    // when it begins (ball_drop.hpp), so any moment of it can be shown.
    struct DropRun {
        bounce::Ball   ball;
        bounce::Flight flight;
        double         perMm = 0.0;            // N: its elastic force when it is squashed 1 mm deep
        float          x = 0.0f, r = 0.0f;     // m: its place along the asphalt, and its radius
        std::vector<D2D1_POINT_2F> in, out;    // its first touch: squash (mm) and force (N), pressed in and springing back
        double         made[4] = {};           // what it was worked out for: height, gravity, air, the ball's stiffness
    };
    struct Ruler {  // lines every `step` up to `most` (m above the asphalt), from x0 to x1
        double step, most;
        float  x0, x1;
    };
    struct PendulumView {  // what the ball drop changes of the view and the panel, to put it back
        View  view, goal;
        bool  ortho, autoOrtho, autoFrame, cameraView, pushIn;
        int   axisView;
        float contentH, fullH, scroll;
    };
    void          openDrop(bool on);
    void          dropCompute();
    void          setDropParam(int id, double v);
    void          dropPick(int ball);  // up close (again: all of them); -1: all of them
    std::wstring  dropTitle(int ball) const;
    double        dropStop() const;    // s: when what is shown lies still
    bool          dropPlaying() const;
    double        dropRate(double t) const;  // simulated seconds a second at time t: slow motion while the balls first touch
    bool          dropSlowed() const;
    void          dropStep(double dt);       // on by dt seconds of the screen's time (back when negative)
    void          dropFrame(double dt);
    bool          dropKey(WPARAM key, bool repeats);
    bool          dropActivate(int button);
    std::wstring  dropClock() const;
    std::wstring  dropRateText() const;
    v3d::V3       dropSlab() const;                  // the asphalt's half sizes; its top is where the heights start
    float         dropRadius(int i) const;           // m: a ball's radius in the picture
    v3d::V3       dropCentre(int i, double t) const; // a ball's centre at time t
    Ruler         dropRuler() const;
    bool          dropRuled() const;
    float         dropDips(int i, v3d::V3 centre) const;
    int           dropFramePoints(v3d::V3* out) const;
    void          dropCamera(double dt);             // updateCamera, for the ball drop
    int           hitDrop(float x, float y) const;   // the ball there in the view, or -1
    bool          drawDropWorld();
    void          drawDropInfo();
    bool          onCanvas(v3d::V3 p, D2D1_POINT_2F& at) const;
    void          drawDropPanel(float& y);
    void          drawDropClose(float& y);
    bool          dropTip(int button, std::wstring& title, std::wstring& about, std::wstring& more, std::wstring& hint) const;
    D2D1_RECT_F   dropHeightPlot() const;
    D2D1_RECT_F   dropForcePlot() const;
    double        dropTimeAt(float x) const;
    int           dropLaneAt(float y) const;
    int           hitDropCurve(float x, float y) const;
    struct ForceLabel {  // a name in the force chart
        int          ball;
        D2D1_RECT_F  at;
        std::wstring name;
        int          hides;  // how much of the curves it covers
    };
    void          makeDropCurves();
    ForceLabel    dropLabel(int ball, const std::wstring& name, D2D1_POINT_2F end, const D2D1_RECT_F& room);
    int           dropCurvesIn(const D2D1_RECT_F& box, int without) const;
    void          drawDropHeights(const D2D1_RECT_F& r);
    void          drawDropForces(const D2D1_RECT_F& r);
    bool                 dropOpen_   = false;
    bool                 dropFresh_  = true;   // to be worked out (again): a slider has changed
    bool                 dropPaused_ = false;
    bool                 dropSlow_   = true;   // slow motion while the balls touch the asphalt for the first time
    bool                 dropForces_ = true;   // F: arrows for the elastic forces
    int                  dropBall_   = -1;     // the ball shown up close, or -1
    int                  hoverDrop_  = -1;     // the ball under the mouse, in the view, the table or a chart
    double               dropT_      = 0.0;    // s since the balls were let go
    double               dropEnd_    = 0.0;    // s: when the last of them lies still
    double               dropParam_[kFixedParams - kRunParams] = {1.0, dp::kEarthGravity, dp::kSeaLevelAirDensity, 8.0, 1.0};
    std::vector<DropRun> drops_;
    unsigned             dropRuns_   = 0;      // times they have been worked out
    PendulumView         pendulumView_{};
    float                dropPanelH_ = 830.0f;  // the panel's height, when last shown
    float                dropFrameKey_[6] = {};  // what the view was framed for
    D2D1_RECT_F          dropName_[kDropBalls] = {};  // where the balls' names are in the view (DIPs)
    // The charts' curves and labels as drawn, kept until the drops or the charts' places change.
    std::vector<D2D1_POINT_2F> dropHeights_[kDropBalls], dropForceIn_[kDropBalls], dropForceOut_[kDropBalls];
    std::vector<ForceLabel>    dropLabels_;
    double                     dropForceTop_ = 1.0, dropSquashTop_ = 1.0;  // N, mm: the ends of the force chart's axes
    float                      dropCurveKey_[10] = {};

    // The hardware bench (W; app/bench.cpp, bench_board.cpp, bench_panel.cpp and bench_view.cpp): the pendulum is driven
    // by motors, servos, drivers, mini-computers, sensors and supplies put together by hand, simulated as they are (hw/).
    // It has a run of its own, which changes places with the pendulum's when the bench is opened and closed.
    struct RunKept;
    struct Pull {  // the mouse pulling at a ball from this time step on
        uint64_t step;
        int      ball;      // 1 or 2; 0: it has let go
        float    x, y;      // m, from the pivot: where it pulls to
    };
    void          openBench(bool on);

    // ---- The circuit lab (lab.cpp): it has the whole window, and what was there before waits
    void                 openLab(bool on);
    void                 openCircuit(const std::wstring& path);
    static bool          isCircuit(const std::wstring& path);  // by its name
    std::unique_ptr<Lab> lab_;               // made when it is opened for the first time
    bool                 labOpen_ = false;
    std::vector<std::pair<std::wstring, std::wstring>> labSettings_;  // until then: its settings

    void          swapRuns(RunKept& r);
    void          benchStart(const hw::Bench& b, const dp::Params& p, const dp::State& s, const std::wstring& title,
                             const std::wstring& note);
    void          loadStarter(int i);
    void          benchChanged();         // after a change of what is on it, or of the pendulum: the run goes on with it
    void          benchPlaced();          // after cards were moved: the run does not notice
    void          benchRebuild();         // the rig and the review, from what is on it now
    void          benchLoad(const Snapshot& s);
    void          benchWithin(dp::State& s) const;  // turns the arms back to where a servo's stops let them be
    void          driveBench();
    dp::Drive     pullDrive() const;      // the mouse pulling at a ball, as torques on the joints
    void          pullTo(int ball, float x, float y);
    bool          benchKey(WPARAM key, bool repeats, bool ctrl);
    bool          benchActivate(int button);
    hw::Part*       pickedPart() { return bench_.find(picked_); }
    const hw::Part* pickedPart() const { return bench_.find(picked_); }
    void          pickPart(int id);
    void          removePicked();
    void          swapPicked(int step);   // for the model `step` further on in the catalogue
    void          addItem(int item);      // onto the bench, wired up as far as it goes
    void          putOnJoint(int item, int id, int joint);
    // The sliders of the bench (kBench0 on): a number of the program's or of the part picked.
    const hw::Field* benchField(int id) const;
    double        benchValue(int id) const;
    double        benchUsual(int id) const;  // what a double-click sets: the catalogue's, or the program's usual one
    void          setBenchValue(int id, double v);
    bool          benchShown(int id) const;
    SliderSpec    specOf(int id) const;
    std::wstring  textOf(int id, double v) const;
    std::wstring  pendulumSetupLines() const;     // of the settings: the pendulum's set-up
    // The shelf of parts at the left, and the board with the parts' cards and wires under the view.
    struct Spot {  // what is under the mouse
        enum What { kNothing, kTab, kTile, kShelf, kCard, kPort, kWire, kBoard, kTool, kSplit, kScope, kScopeTab, kBody, kTarget, kBall };
        What what = kNothing;
        int  id   = -1;  // the tab; the catalogue's item (or the rig); the part; the wire's place in the list; the tool; the ball
        int  port = -1;
        bool operator==(const Spot& o) const { return what == o.what && id == o.id && port == o.port; }
    };
    struct Grab {  // what the mouse holds
        Spot          spot;
        float         x = 0.0f, y = 0.0f;    // where it was pressed (DIPs)
        float         dx = 0.0f, dy = 0.0f;  // from there to the corner of the card (board units), or where the board was
        bool          moved  = false;        // far enough to be a drag
        bool          pushed = false;        // what it changes can be undone
        bool          hasWire = false;       // a wire's end pulled out, and the wire it was
        hw::Wire      wire{};
    };
    void          fitBoard();
    D2D1_RECT_F   boardRoom() const;     // where the cards are: the board without its heading
    D2D1_POINT_2F toBoard(float x, float y) const;
    D2D1_POINT_2F fromBoard(D2D1_POINT_2F q) const;
    static bool   onRight(int port);     // on which side of its card a port is
    static D2D1_POINT_2F portPlace(const hw::Part& p, int port);
    static void   wirePath(D2D1_POINT_2F a, bool aRight, D2D1_POINT_2F b, bool bRight, std::vector<D2D1_POINT_2F>& out);
    void          wireRoute(size_t wire, std::vector<D2D1_POINT_2F>& out) const;  // round the cards in its way
    bool          portAt(D2D1_POINT_2F q, float reach, int& part, int& port) const;
    int           cardAt(D2D1_POINT_2F q) const;
    int           wireAt(D2D1_POINT_2F q, float reach) const;
    void          freePlace(float& x, float& y, int except) const;  // the nearest place on the grid where a card fits
    Spot          benchSpot(float x, float y) const;
    bool          benchDown(float x, float y, bool doubleClick);
    void          benchMove(float x, float y);
    void          benchUp(float x, float y);
    void          benchCancel();
    void          dropItem(int item, float x, float y);
    void          dropWire(const Grab& g, float x, float y);
    int           matingPort(const Grab& g, D2D1_POINT_2F q, int& part) const;  // where the wire held would go, or -1
    void          benchWheel(float x, float y, double notches);
    void          zoomBoard(float x, float y, float factor);
    void          boardTool(int tool);
    bool          overShelf(float x) const { return !focus_ && x < shelf_.right; }
    bool          carrying() const { return (grab_.spot.what == Spot::kTile || grab_.spot.what == Spot::kBody) && grab_.moved; }
    int           carriedItem() const;   // the catalogue's item the mouse carries, or -1
    std::vector<int> shelfItems() const;
    D2D1_RECT_F   shelfTabRect(int i) const;
    D2D1_RECT_F   shelfRoom() const;     // where the tiles are
    D2D1_RECT_F   shelfTile(int i) const;
    D2D1_RECT_F   toolRect(int i) const;
    void          drawShelf();
    void          drawBoard();
    void          drawPartIcon(int item, const D2D1_RECT_F& r, float alpha);
    void          drawCard(const hw::Part& p);
    void          drawPorts(const hw::Part& p);
    void          drawCarried();
    std::wstring  cardLine(const hw::Part& p) const;
    int           partLevel(int id, int& finding) const;  // how bad the review finds a part
    static uint32_t portColor(int port);
    std::wstring  fitted(const std::wstring& s, float width, FontId f);  // cut short with an ellipsis where it is too long
    // The panel: the program, the part picked, the review.
    void          drawBenchPanel(float& y);
    void          drawBenchPart(float& y);
    void          drawReview(float& y);
    struct Reading {  // of the part picked: what it is, and as a bar how much of the limit
        std::wstring label, value;
        float        share = -1.0f;  // (< 0: no bar)
        int          level = 0;      // as in the review: fine, or how bad
    };
    std::vector<Reading> partReadings(const hw::Part& p) const;
    double        sensorReads(int joint) const;  // the angle it gives (rad)
    void          readBench();           // the cards' and the panel's readings, a few times a second
    void          drawToggle(int id, float x, float y, float w, const std::wstring& label, bool on);
    bool          benchTip(int item, std::wstring& title, std::wstring& about, std::wstring& more, std::wstring& hint) const;
    std::wstring  itemFacts(const hw::Item& it, const double* v) const;
    // The view: the motors on the joints, the electronics by the stand, the target, and the scope.
    struct Body {  // a part in the view: a box, or a cylinder along ay
        int     part  = -1;
        bool    round = false;
        v3d::V3 c, ax, ay, az;  // its centre, and from there to its sides (m)
    };
    float         benchRoom() const;     // m: what a motor on the elbow needs behind arm 1
    bool          motorBody(int joint, Body& b) const;
    bool          sensorBody(int joint, Body& b) const;
    void          drawCables(uint32_t self);
    std::vector<Body> floorBodies() const;
    void          drawBody(const Body& b, uint32_t self);
    void          drawBenchBodies(uint32_t self1, uint32_t self2);
    int           hitBody(float x, float y) const;  // the part there in the view, or -1
    bool          planePoint(float x, float y, float plane, double& wx, double& wy) const;  // from the pivot, y up
    int           jointAt(float x, float y) const;  // the joint nearest to the mouse
    bool          jointPlace(int joint, D2D1_POINT_2F& at) const;
    void          drawBenchInfo();
    void          drawKeys(float x, float& y, float right);  // what the trails' colours and the arrows are
    void          drawScope();
    D2D1_RECT_F   scopeRect() const;
    D2D1_RECT_F   scopePlot() const;
    D2D1_RECT_F   scopeTabRect(int i) const;
    bool          targetPlace(D2D1_POINT_2F at[3], float& radius) const;  // the pivot, the elbow and the ring, where the program wants them
    void          targetTo(float x, float y);
    std::wstring  benchStatus(uint32_t& color) const;
    bool          runBadge(std::wstring& label, std::wstring& brief, uint32_t& color) const;  // paused, rewound or replaying
    bool                             benchOpen_ = false;
    std::shared_ptr<RunKept>         otherRun_;       // the run that waits: the pendulum's while the bench is open, else the bench's
    hw::Bench                        bench_;
    std::shared_ptr<const hw::Bench> benchShared_;    // the same, as the snapshots and the undo records keep it
    hw::Rig                          benchRig_;       // the bench as it is simulated
    hw::State                        hwState_;
    std::vector<hw::Finding>         findings_;       // the review
    std::vector<Pull>                pulls_;          // in order of time
    size_t                           pullNext_ = 0;   // the first of them still to come
    Pull                             pull_{0, 0, 0.0f, 0.0f};  // the one in force
    std::wstring                     benchSetup_;     // from the settings: the bench as it was left
    std::wstring                     pendulumSetup_;  // for the settings: the pendulum's set-up, while the bench is open
    int                              picked_ = 0;     // the part whose values the panel shows (its id; 0: the pendulum)
    hw::Wire                         pickedWire_{};
    bool                             wirePicked_ = false;
    bool                             allValues_  = false;
    mutable std::wstring             benchLabel_[kParamCount - kBench0];
    D2D1_RECT_F  shelf_{}, board_{};         // the shelf, and the board (DIPs)
    float        boardShare_ = 0.42f;        // the board's share of the height
    float        boardZoom_ = 1.0f, boardX_ = 0.0f, boardY_ = 0.0f;  // DIPs a unit, and where the board's origin is in its room
    bool         boardFitted_ = true;        // it shows all the cards, until the user moves it
    int          shelfTab_    = 1;           // see kShelfTabs
    float        shelfScroll_ = 0.0f;
    Spot         hoverSpot_;
    Grab         grab_;
    int          scopeShows_ = 0;            // angles, torques, currents or temperatures
    std::vector<std::pair<int, std::wstring>> cardText_;  // the cards' readings, by part
    std::vector<Reading> readings_;          // the panel's, of part readingsOf_
    int          readingsOf_ = -1;
    double       readAt_     = -1.0;

    // agent mode
    void         setAgent(bool on);
    void         openPolicy(const std::wstring& path);

    // Saving and sharing: set-ups as text (files or the clipboard), pictures of the window.
    std::wstring setupText(bool oneLine, const std::wstring& name, const dp::State* state = nullptr) const;
    // Settings kept between runs (%APPDATA%\Double Pendulum\settings.ini): the window, what is shown,
    // and the set-up last used, from its start.
    std::wstring settingsSetup_;  // the set-up as read, kept if agent mode was on at the end
    void         loadSettings(int showCmd, bool setupGiven);
    void         applySettings(const std::wstring& text, int showCmd, bool setupGiven);
    std::wstring settingsText(const WINDOWPLACEMENT* wp) const;  // (the window's lines only with its placement)
    void         saveSettings();
    bool         loadSetupText(const std::wstring& text, const std::wstring& name, const std::wstring& note);
    void         saveSetupDialog();
    void         openSetupDialog();
    void         openSetupFile(const std::wstring& path);
    void         copySetup();
    void         pasteSetup();
    void         savePicture();  // during render, after drawing, before presenting
    void         showNotice(const std::wstring& text, bool bad = false);
    void         drawNotice();
    void         drawLink(int id, float& right, float y, const std::wstring& label, bool accent = false);
    std::wstring setupTitle_, setupNote_;  // a set-up opened or pasted: its name and where it came from
    std::wstring notice_;                  // a short message at the bottom of the view, until noticeUntil_
    double       noticeUntil_ = 0.0;
    bool         noticeBad_   = false;
    bool         pictureWanted_ = false;  // F12: the next frame is saved
    ID3D11Texture2D* staging_   = nullptr;  // the back buffer copied where the CPU can read it
    // The map of chaos (M): over the 3D view, how soon an arm goes over the top from every pair of
    // starting angles, computed on the GPU a pass a frame, and read back a frame late.
    static constexpr int    kMapSize    = 384;    // pixels a side
    static constexpr double kMapSeconds = 60.0;   // simulated time it looks ahead
    static constexpr double kMapFastest = 0.5;    // s: the colour scale's start (log scale)
    bool                       mapOpen_ = false, mapDone_ = false, mapFresh_ = true, mapPending_ = false;
    bool                       mapFailed_ = false;
    double                     mapT_ = 0.0, mapPendingT_ = 0.0, mapShownT_ = 0.0, mapH_ = 0.005, mapSteps_ = 40.0;
    dp::Params                 mapParams_;
    std::vector<float>         mapFlip_;     // as the shader keeps them, for the readout
    std::vector<uint8_t>       mapCant_;     // 1 where the pendulum has too little energy ever to go over
    std::vector<uint32_t>      mapPixels_;
    ID3D11ComputeShader*       mapCS_      = nullptr;
    ID3D11Buffer*              mapState_   = nullptr, *mapFlipBuf_ = nullptr, *mapStaging_ = nullptr, *mapCB_ = nullptr;
    ID3D11UnorderedAccessView* mapStateUAV_ = nullptr, *mapFlipUAV_ = nullptr;
    ID2D1Bitmap*               mapBitmap_  = nullptr;
    D2D1_RECT_F                mapRect_{};    // where the image is drawn
    bool  mapInit();
    void  mapRelease();
    void  mapUpdate(double dt);  // during render: read back the last pass, and run the next
    void  drawMap();
    bool  mapAngles(float x, float y, double& th1, double& th2) const;
    float mapValueAt(double th1, double th2, bool& cant) const;  // the shader's flip value there
    void  mapStart(double th1, double th2);
    std::wstring mapSays(float f, bool cant) const;
    // A short GIF of the 3D view (Shift+F12): frames kept while recording, then written on a thread.
    void startGif();
    void stopGif();
    void captureGifFrame();  // during render, like savePicture
    void readGifFrame();     // the frame copied last time: read a frame later, so the GPU has finished it
    bool                              gifPending_ = false;
    double                            gifPendingAt_ = 0.0;
    void gifSaved(bool ok, std::wstring* message);
    bool                              gifRecording_ = false, gifSaving_ = false;
    double                            gifStart_ = 0.0, gifNext_ = 0.0;
    int                               gifSrcW_ = 0, gifSrcH_ = 0, gifW_ = 0, gifH_ = 0, gifTenths_ = -1;
    std::vector<std::vector<uint8_t>> gifFrames_;  // 24-bit BGR, gifW_ x gifH_
    std::vector<double>               gifTimes_;   // when each was shown, from the start
    ID3D11Texture2D*                  gifStaging_ = nullptr;
    std::thread                       gifThread_;
    std::wstring                      windowTitle_;
    void         pollPolicy(bool now);
    void         takeOver();
    void         controlMotors();
    bool         decisionDue(double t, double h, double& next) const;
    bool         decide(const dp::State& s, double& hold, double* action);
    void         predictPoses(double ahead, double every, std::vector<PoseSample>& out);
    void         trackPoses();
    bool         agentActive() const { return agentOn_ && policyLoaded_; }

    // input
    D2D1_POINT_2F toPanel(float x, float y) const;
    bool          inCanvas(float x, float y) const;
    int           hitBall(float x, float y) const;
    int           hitSlider(D2D1_POINT_2F q, bool trackOnly) const;
    int           hitButton(D2D1_POINT_2F q) const;
    void          updateHover();
    void          onMouseDown(float x, float y, bool doubleClick);
    void          onMouseMove(float x, float y);
    void          onMouseUp(float x, float y);
    void          onNavButton(int button, bool down, float x, float y);
    void          beginNav(Nav mode, int button, float x, float y);
    void          endNav(bool apply);
    void          onWheel(float x, float y, double notches, WPARAM keys);
    void          onKey(WPARAM key, LPARAM lp);
    bool          windowKey(WPARAM key, LPARAM lp);
    void          setFocus(bool on);
    void          setFullscreen(bool on);
    bool          overPanel(float x) const { return !focus_ && x >= panel_.left; }
    void          onNumpad(int key);
    void          onCaptureLost();
    void          activate(int button);
    void          beginDrag(int ball);
    void          dragTo(float x, float y);
    void          endDrag();
    void          setSliderFromX(int id, float panelX);
    LPCWSTR       cursorShape() const;

    // window
    HWND  hwnd_      = nullptr;
    float dpi_       = 96.0f;  // the window's DPI times the text size (what Direct2D draws at)
    float winDpi_    = 96.0f;  // the window's DPI
    float textSize_  = 1.0f;   // as chosen (Ctrl+= / Ctrl+-); the window may allow less
    float panelScroll_ = 0.0f; // DIPs: when larger text makes the panel taller than the window
    float panelMaxScroll() const { return std::max(0.0f, panelContentH_ * panelScale_ - clientH_); }
    void  setTheme(bool light);
    void  setTextSize(float size);
    float clientW_   = 1.0f, clientH_ = 1.0f;  // DIPs
    bool  minimized_ = false, occluded_ = false;
    bool  trackingMouse_ = false, mouseInside_ = false;
    float mouseX_ = 0.0f, mouseY_ = 0.0f;

    // device-independent resources
    ID2D1Factory1*     d2d_         = nullptr;
    IDWriteFactory*    dwrite_      = nullptr;
    ID2D1StrokeStyle*  roundStroke_ = nullptr;  // round caps and joins: rods, outlines
    ID2D1StrokeStyle*  plotStroke_  = nullptr;  // round caps, bevel joins: long polylines (cheaper to tessellate)
    ID2D1StrokeStyle*  dashStroke_  = nullptr;
    ID2D1StrokeStyle*  cursorStroke_ = nullptr;  // the 3D cursor's ring: 8 dashes, for a 10 DIP radius at 1.5 DIPs
    IDWriteTextFormat* font_[kFontCount] = {};
    DWRITE_TEXT_ALIGNMENT fontAlign_[kFontCount] = {};
    std::unordered_map<std::wstring, TextEntry> textCache_[kFontCount];
    unsigned frameCounter_ = 0;

    // device resources: Direct3D draws the 3D view and Direct2D the interface over it, both into
    // the back buffer of the window's swap chain
    ID3D11Device*             d3d_        = nullptr;
    ID3D11DeviceContext*      d3dContext_ = nullptr;
    IDXGISwapChain1*          swapChain_  = nullptr;
    ID3D11Texture2D*          backBuffer_ = nullptr;
    ID2D1Device*              d2dDevice_  = nullptr;
    ID2D1DeviceContext*       dc_         = nullptr;  // Direct2D, drawing into target_
    ID2D1Bitmap1*             target_     = nullptr;  // the back buffer, as Direct2D sees it
    ID2D1SolidColorBrush*     brush_      = nullptr;
    ID2D1LinearGradientBrush* background_ = nullptr;
    v3d::Renderer             renderer_;
    std::wstring              renderError_;  // why the 3D view cannot be shown (empty: it can)
    ID2D1DeviceContext1*      dc1_ = nullptr;  // dc_ as Direct2D 1.2 has it, to keep tessellations (null before Windows 8.1)

    // what is kept from frame to frame, so as not to draw it again
    RetainedLayer              panelLayer_, overlayLayer_;  // the side panel; the labels and controls over the 3D view
    RetainedLayer              energyLayer_, phaseLayer_;   // the charts' insides: grids and labels
    RetainedLayer              scopeLayer_;                 // the circuit lab's instruments (its sheet and panels take the others)
    ID2D1Bitmap1*              retained_ = nullptr;         // what the layers draw, each in its area: the window's size
    RetainedLayer*             rec_  = nullptr;             // the layer being recorded
    bool                       live_ = false;               // the calls being recorded are live ones
    std::vector<D2D1_RECT_F>   recClips_;                   // the clips recorded and in force (DIPs), innermost last
    DrawCall                   call_;                       // the call being recorded
    CurveChunk                 energyCurves_;                // the energy chart's kept curves
    std::vector<CurveChunk>    phaseChunks_;                 // the configuration plot's, oldest first
    ChunkKey                   energyKey_, phaseKey_;        // what they were made for
    ID2D1StrokeStyle*          dash_      = nullptr;         // dashStroke_ starting at dashPhase_
    float                      dashPhase_ = 0.0f;
    std::vector<D2D1_POINT_2F> chunkPoints_;
    std::vector<size_t>        chunkFigures_;

    // simulation
    dp::Simulation sim_;
    dp::Params     params_;
    dp::Params     presetParams_;
    dp::State      initial_;
    int            preset_      = 0;
    double         timeScale_   = 1.0;
    double         accumulator_ = 0.0;
    bool           paused_      = false;
    bool           showTrail_   = true;
    bool           showGhosts_  = false;  // G: see-through copies of the arms at earlier moments
    bool           motionBlur_  = true;   // B: the arms smear as they move, while the run plays
    bool           showForces_  = false;  // F: arrows on the balls for velocity, weight and the arms' pull
    // Chaos (K): copies of the pendulum with ball 2 started a hair off, stepped along with it, to watch
    // them agree and then split. They start again whenever the pendulum is put somewhere (a restart, a
    // drag, a rewind): the state they were last stepped with is no longer the pendulum's.
    static constexpr int    kTwins     = 8;
    static constexpr double kTwinNudge = 0.001 * kPi / 180.0;  // rad: copy k is (k + 1) times this off
    struct TwinPoint {
        double t;
        float  x, y;  // ball 2, from the pivot (m)
    };
    struct SpreadPoint {
        float t;       // s since they started
        float degrees; // the largest angle between a copy's arm and the pendulum's
    };
    bool                     chaos_ = false;
    bool                     twinsSeeded_ = false;
    dp::State                twins_[kTwins];
    bool                     twinOk_[kTwins] = {};
    std::vector<TwinPoint>   twinTrail_[kTwins];
    std::vector<v3d::LinePoint> twinLine_;
    dp::State                twinMain_;           // the pendulum's state the copies were last stepped with
    double                   twinStart_  = 0.0;   // simulated time they started at
    double                   twinApart_  = -1.0;  // s after the start when they were first 1 degree apart
    double                   lastSpreadT_ = -1.0, lastTwinTrailT_ = -1.0;
    std::vector<SpreadPoint> spread_;
    void   seedTwins();
    void   syncTwins();
    void   stepTwins(double h);
    void   sampleTwins();
    double twinSpread() const;     // degrees
    double twinTenfold() const;    // seconds for the spread to grow tenfold, from a fit; 0 before it can tell
    void   drawChaosCard(float x, float& y);
    bool           showHelp_    = false;
    bool           focus_       = false;  // Tab: the side panel and the plots are hidden, the 3D view fills the window
    bool           fullscreen_  = false;  // F11: the window covers its monitor, with no frame
    WINDOWPLACEMENT windowed_{};          // where the window was before it went full screen

    // agent mode: a policy trained by ppo_train.exe drives motors in the two bearings
    bool                       agentOn_      = false;
    bool                       policyLoaded_ = false;
    rl::Checkpoint             policy_;
    std::wstring               policyPath_;             // the checkpoint file in use, watched for updates
    std::wstring               policyError_;            // why it could not be loaded (empty: no file yet)
    FILETIME                   policySeen_{};           // last-write time of the file last read
    double                     policyNextCheck_ = 0.0;  // wall-clock time of the next look at the file
    rl::ActorCritic::Workspace policyWs_;
    rl::Mat                    policyObs_{1, rl::kObsDim}, policyAct_;
    double                     agentAction_[rl::kMaxAct] = {};  // clipped action, held between decisions
    double                     agentNextControl_  = 0.0;       // simulated time of the next decision
    double                     agentUprightSince_ = -1.0;      // start of the current upright stretch (-1: not upright)
    std::shared_ptr<const rl::Balancer> balancer_;  // the LQR near the top, for a policy trained with lqr_handover
    bool                                lqrOn_ = false;  // the LQR drives the motors at the moment
    double                              lqrHold_ = 0.0;  // Balancer::in_control's hold, carried between decisions

    // history
    Ring<TrailPoint>   trail_{kTrailCount};
    Ring<EnergySample> energy_{kEnergyCount};
    Ring<PhasePoint>   phase_{kPhaseCount};
    double lastTrailT_ = 0.0, lastEnergyT_ = 0.0, lastPhaseT_ = 0.0;
    double trailFrom_  = -1.0;  // the trail starts after this time (when an arm's length was changed)

    // rewind: snapshots of the last minute of the run. While the past is shown (replay_), the run goes
    // on from it as it went before, through the snapshots ahead, and is live again after the last one.
    Ring<Snapshot> snaps_{kSnapCount};
    uint64_t       steps_       = 0;      // time steps since the run started
    double         lastSnapT_   = 0.0;
    bool           replay_      = false;
    size_t         nextSnap_    = 0;      // in a replay: the snapshot ahead
    bool           scrubbing_   = false;  // dragging along the energy chart's time axis
    bool           scrubPaused_ = false;  // paused when that began
    bool           hoverChart_  = false;  // the mouse is over the chart's time axis
    // Poincare section (P): where arm 2 is (angle, angular velocity) each time arm 1 swings forward
    // through straight down, over the whole run, shown in the configuration chart instead of the path.
    struct SectionPoint {
        double t;
        float  a2, w2;  // rad (wrapped), rad/s
    };
    // The dots come from a copy of the run stepped ahead of it, a few milliseconds a frame while the
    // section shows (the same parameters, integrator and step: the same motion), so that thousands
    // gather in seconds. The copy starts afresh from the pendulum when it is put somewhere else.
    static constexpr size_t   kSectionMost   = 20000;    // crossings
    static constexpr double   kSectionLength = 36000.0;  // s of simulated time
    // The run's data for CSV export (Ctrl+E): 100 rows a simulated second, the last 10 minutes, as the
    // run is computed (a replay goes over rows already kept; a change after a rewind drops the old future).
    struct LogRow {
        double t, th1, th2, w1, w2;               // s, rad (not wrapped: full turns count), rad/s
        float  x1, y1, x2, y2, v1, v2;            // the balls from the pivot (m, y up), their speeds (m/s)
        float  kinetic, potential, lost, work;    // J
        float  u1, u2;                            // N m: the motors
        float  ref1, ref2, amps1, amps2, heat1, heat2, volts, amps, load;  // on the hardware bench: where the program wants
    };                                            // the joints (rad), A, deg C of the windings; V, A, how busy (0 to 1)
    static constexpr double kLogDt      = 0.01;
    static constexpr size_t kLogMostRows = 60000;
    std::vector<LogRow> log_;
    LogRow       benchMeans(double seconds) const;  // over the last of them: torques and currents as root mean squares
    LogRow       recent_{};                         // the last quarter of a second's (see readBench)
    // Undo (Ctrl+Z) and redo (Ctrl+Y): what was changed on purpose. A record holds the settings and the
    // moment shown; a change that moved the pendulum (a preset, a set-up, a throw, a restart) puts it
    // back where it was, a change of a slider or the integrator only the setting, the run going on.
    struct UndoRecord {
        std::wstring   what;  // as the notice says it
        bool           moved;
        dp::Params     params, presetParams;
        dp::Integrator method;
        double         step, timeScale;
        int            preset;
        std::wstring   title, note;
        dp::State      initial, state;
        // The run itself, for the latest records that moved the pendulum: undoing one brings it all back,
        // its time, trail, charts and rewind. (Without it, the pendulum starts again from the moment kept.)
        struct Run {
            dp::Simulation     sim;
            uint64_t           steps;
            Ring<TrailPoint>   trail;
            Ring<EnergySample> energy;
            Ring<PhasePoint>   phase;
            Ring<Snapshot>     snaps;
            std::vector<LogRow> log;
            std::vector<Pull>   pulls;
            hw::State           hardware;
            double lastTrailT, lastEnergyT, lastPhaseT, lastSnapT, trailFrom;
        };
        std::shared_ptr<const Run> run;
        std::shared_ptr<const hw::Bench> bench;  // what was on the hardware bench
    };
    static constexpr int kUndoRuns = 6;  // records that keep their run (a few MB each)
    void trimUndoRuns();
    std::vector<UndoRecord> undo_, redo_;
    int    undoGroup_  = -1;    // the slider whose changes go on as one (a drag, wheel turns, + and -)
    double undoGroupT_ = -1e9;
    bool   undoQuiet_  = true;  // (while starting up)
    UndoRecord undoRecord(const std::wstring& what, bool moved) const;
    void       pushUndo(const std::wstring& what, bool moved);
    void       undoRedo(bool redo);
    void exportCsvDialog();
    std::string csvText(size_t& rows) const;  // the run up to the moment shown, as CSV
    bool                      poincare_ = false;
    std::vector<SectionPoint> section_;
    dp::Simulation            secSim_;
    bool                      secSeeded_ = false, secDone_ = false;
    dp::State                 secLast_;              // the pendulum's state at the last look, to notice jumps
    double                    secLastT_ = -1.0;
    dp::Params                secParams_;
    dp::Integrator            secMethod_ = dp::Integrator::RK4;
    double                    secStep_   = 0.0;
    std::vector<uint16_t>     secHits_;              // dots per pixel of the bitmap
    std::vector<uint32_t>     secPixels_;
    ID2D1Bitmap*              secBitmap_ = nullptr;
    int                       secW_ = 0, secH_ = 0;  // the bitmap's pixels
    size_t                    secDrawn_ = 0;         // dots in it
    float                     secRange_ = 0.0f, secRangeDrawn_ = -1.0f;  // rad/s, half the height
    D2D1_RECT_F               phaseMode_[2] = {};    // the Path / Poincare switch, window DIPs
    int                       hoverPhaseMode_ = -1;
    void sectionTrack();    // every frame: whether the pendulum was put somewhere else
    void sectionCompute();  // while it shows: step the copy on
    void drawSectionPlot(const D2D1_RECT_F& plot);
    double         chartEnd_    = 0.0;    // in a replay: the time at the chart's right edge

    // layout (DIPs)
    D2D1_RECT_F   canvas_{}, panel_{}, energyRect_{}, phaseRect_{};
    float         panelScale_    = 1.0f;
    float         panelContentH_ = 890.0f;
    double        energyTop_  = 0.0;   // y-axis top of the energy chart
    double        energyTarget_ = 0.0; // the top energyTop_ is easing towards

    // 3D view
    Rig         rig_;
    v3d::Camera camera_;              // the last frame's camera, for picking
    View        view_, viewGoal_;     // the view shown, and the one it eases towards (Blender's smooth view)
    bool        viewReady_  = false;
    bool        ortho_      = false;  // orthographic projection (numpad 5)
    bool        autoOrtho_  = false;  // made orthographic by an axis view: orbiting turns it back (auto perspective)
    bool        autoFrame_  = true;   // the view shows the whole rig and follows its size, until the user pans or zooms
    bool        cameraView_ = true;   // the camera view (numpad 0), which the program starts with
    int         axisView_   = 0;      // 1-6: right, left, back, front, top, bottom view (as gizmo item + 1); 0: none
    ReachOutline reach_;              // where the pendulum can get with frameEnergy_, or where it balances
    double      frameEnergy_    = 0.0;    // J: the energy the view is framed for (infinite in agent mode)
    bool        frameEnergyNew_ = true;   // started, thrown or changed: frame for the energy it has now
    bool        closeUp_        = false;  // agent mode: the view is closed in on the pendulum balancing upright
    bool        pushIn_         = false;  // the view is moving in to that close-up, slowly, towards ...
    View        pushGoal_;                // ... this goal (any other goal moves at the usual pace)
    bool        track_          = false;  // agent mode, until it balances: the view follows the pendulum
    double      trackTime_      = -1.0;   // the simulated time it was last framed for
    ReachOutline upright_;                // where the pendulum is while it balances: the close-up's room
    std::vector<PoseSample> poseHistory_, poses_;  // its recent poses; those and the ones ahead
    float       frameKey_[18] = {};   // what the view was framed for: the rig, the canvas, the pendulum, its energy
    std::vector<v3d::LinePoint> trailPoints_;
    std::vector<v3d::V3>        arcPoints_;
    Nav   nav_       = Nav::None;     // orbiting, panning or zooming with the mouse
    int   navButton_ = 0;             // the button doing it: 1 left, 2 middle, 3 right
    float navX_ = 0.0f, navY_ = 0.0f;
    int   hoverGizmo_ = -1, gizmoPress_ = -1;  // gizmo items (see GizmoBall)
    bool  gizmoMoved_ = false;        // the press on the gizmo turned into a drag
    float pressX_ = 0.0f, pressY_ = 0.0f;

    // widgets (panel coordinates)
    D2D1_RECT_F sliderRow_[kParamCount]   = {};
    D2D1_RECT_F sliderHit_[kParamCount]   = {};
    float       sliderX0_[kParamCount]    = {};
    float       sliderX1_[kParamCount]    = {};
    D2D1_RECT_F buttonRect_[kButtonCount] = {};
    D2D1_RECT_F sliderValue_[kParamCount] = {};  // where each slider's value is shown: a click types one
    int hoverSlider_ = -1, activeSlider_ = -1;
    // typing a value
    int          typing_ = -1;        // the slider whose value is being typed, or -1
    std::wstring typed_;
    size_t       caret_     = 0;
    bool         typedAll_  = false;  // all of it is selected: a key typed replaces it
    bool         typedBad_  = false;  // Enter found no value in it
    double       typedUnit_ = 1.0;    // what a number typed without a unit is multiplied by
    std::wstring typedUnitText_;      // that unit, shown in the box
    double       caretSince_ = 0.0;   // the caret blinks from then
    // tooltips: what the mouse rests on (a slider, or kTipButton + a button), and since when
    static constexpr int kTipButton = 100, kTipSpot = 1000;  // (kTipSpot on: something of the hardware bench's)
    int          tipItem_  = -1;
    double       tipSince_ = 0.0;
    int          noteSlider_ = -1;    // a note under a typed value (kept within the range), until noteUntil_
    std::wstring note_;
    double       noteUntil_ = 0.0;
    int hoverButton_ = -1, pressedButton_ = -1;
    int hoverBall_   = 0, dragBall_ = 0;
    struct DragSample { double t, angle; };
    std::vector<DragSample> dragSamples_;

    // timing
    double lastFrame_ = 0.0;
    double fps_       = 0.0;
    bool   waited_    = false;  // the last frame ended by waiting for input
};

}  // namespace dpapp
