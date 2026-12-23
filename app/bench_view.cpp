// app/bench_view.cpp - the hardware bench in the 3D view: the motors and sensors on their joints, the electronics beside
// the stand and the cables between them, the target to drag, the scope, and the texts over the view.
#include "app.hpp"

namespace dpapp {

using v3d::V3;

namespace {
// A motor's or servo's half sizes as it is mounted (m): across the arm, along the shaft and along the arm, and how far
// the shaft is from its middle, along the arm. True: it is round.
bool mountedSize(const hw::Item& it, V3& half, float& off) {
    constexpr float mm = 0.0005f;  // (half a millimetre)
    const float *   s  = it.size;
    off                = 0.0f;
    if (s[2] <= 0.0f) {
        half = {s[0] * mm, s[1] * mm, s[0] * mm};
        return true;
    }
    const bool tall = it.type == hw::tHobby || std::strcmp(it.key, "sts3215") == 0;  // the shaft comes out at the top, by one end
    half            = tall ? V3{s[2] * mm, s[1] * mm, s[0] * mm} : V3{s[0] * mm, s[2] * mm, s[1] * mm};
    if (it.kind == hw::kServo) off = std::max(0.0f, half.z - half.x);
    return false;
}

v3d::Material material(v3d::V3 color, float metallic, float roughness, uint32_t self) {
    v3d::Material m;
    m.color     = color;
    m.metallic  = metallic;
    m.roughness = roughness;
    m.selfMask  = self;
    return m;
}

struct ScopeTab {
    const wchar_t *name, *unit;
};
const ScopeTab kScopeTabs[4] = {{L"Angle", U_DEG}, {L"Torque", L"N" U_DOT L"m"}, {L"Current", L"A"}, {L"Heat", U_DEG L"C"}};

bool shown(const D2D1_RECT_F& r) { return r.right > r.left && r.bottom > r.top; }
}  // namespace

// ---- The parts in the view ------------------------------------------------------------------------------------
float App::benchRoom() const {
    float room = 0.0f;
    for (const hw::Part* p : {bench_.actuator(1), bench_.sensor(1)}) {  // (behind the elbow; a gyroscope is on the arm)
        if (!p || p->info().type == hw::tImu) continue;
        V3    half;
        float off = 0.0f;
        mountedSize(p->info(), half, off);
        room += 2.0f * half.y;
    }
    return room > 0.0f ? room + 0.003f : 0.0f;
}

// The motor on a joint: the shoulder's behind the bearing block, the elbow's behind ball 1, turning with arm 1.
bool App::motorBody(int joint, Body& b) const {
    const hw::Part* p = bench_.actuator(joint);
    if (!p) return false;
    const Rig& g = rig_;
    V3         half;
    float      off = 0.0f;
    b.part         = p->id;
    b.round        = mountedSize(p->info(), half, off);
    V3 along{0.0f, 0.0f, -1.0f}, across{1.0f, 0.0f, 0.0f}, shaft{0.0f, g.block.y + g.blockHalf.y, g.H};
    if (joint == 1) {
        const float s1 = static_cast<float>(std::sin(sim_.state().th1)), c1 = static_cast<float>(std::cos(sim_.state().th1));
        const float L1 = static_cast<float>(sim_.params().arm[0].length);
        along  = {s1, 0.0f, -c1};
        across = {c1, 0.0f, s1};
        shaft  = V3{L1 * s1, g.y1 + g.e1, g.H - L1 * c1};
    }
    // (the shoulder's hangs down from its shaft, the elbow's reaches back along arm 1)
    b.c  = shaft + V3{0.0f, half.y, 0.0f} + along * (joint ? -off : off);
    b.ax = across * half.x;
    b.ay = {0.0f, half.y, 0.0f};
    b.az = along * -half.z;
    return true;
}

// The sensor on a joint: behind its motor, or in the motor's place; one that feels which way is down is on the arm.
bool App::sensorBody(int joint, Body& b) const {
    const hw::Part* p = bench_.sensor(joint);
    if (!p) return false;
    const Rig&       g  = rig_;
    const dp::State& st = sim_.state();
    V3               half;
    float            off = 0.0f;
    b.part  = p->id;
    b.round = mountedSize(p->info(), half, off);
    const float s1 = static_cast<float>(std::sin(st.th1)), c1 = static_cast<float>(std::cos(st.th1)),
                L1 = static_cast<float>(sim_.params().arm[0].length);
    const V3    along1{s1, 0.0f, -c1}, elbow{L1 * s1, 0.0f, g.H - L1 * c1};
    V3          along = joint ? along1 : V3{0.0f, 0.0f, -1.0f};
    if (p->info().type == hw::tImu) {
        const float s2 = static_cast<float>(std::sin(st.th2)), c2 = static_cast<float>(std::cos(st.th2)),
                    L2 = static_cast<float>(sim_.params().arm[1].length);
        if (joint) along = {s2, 0.0f, -c2};
        else along = along1;
        b.c = (joint ? elbow + V3{0.0f, g.y2 - g.rod2 - half.y, 0.0f} : V3{0.0f, g.y1 - g.rod1 - half.y, g.H}) + along * (0.5f * (joint ? L2 : L1));
    } else {
        Body  motor;
        float back = joint ? g.y1 + g.e1 : g.block.y + g.blockHalf.y;
        if (motorBody(joint, motor)) back += 2.0f * v3d::length(motor.ay);
        b.c = (joint ? elbow : V3{0.0f, 0.0f, g.H}) + V3{0.0f, back + half.y, 0.0f};
    }
    b.ax = V3{-along.z, 0.0f, along.x} * half.x;
    b.ay = {0.0f, half.y, 0.0f};
    b.az = along * -half.z;
    return true;
}

// The supplies stand to the left of the stand, the computer and the drivers to its right.
std::vector<App::Body> App::floorBodies() const {
    std::vector<Body> out;
    const Rig&        g     = rig_;
    const float       front = g.base.y - g.baseHalf.y, gap = 0.02f;
    float             left = g.base.x - g.baseHalf.x - gap, right = g.base.x + g.baseHalf.x + gap;
    for (int pass = 0; pass < 2; ++pass)  // the computer next to the stand, then the drivers
        for (const hw::Part& p : bench_.parts) {
            const hw::Item& it    = p.info();
            const bool      power = it.kind == hw::kPower;
            if (!(pass == 0 ? power || it.kind == hw::kComputer : it.kind == hw::kDriver)) continue;
            const V3 half{0.0005f * it.size[0], 0.0005f * it.size[2], 0.0005f * it.size[1]};
            Body     b;
            b.part = p.id;
            b.c    = {power ? left - half.x : right + half.x, front + 0.01f + half.y, half.z};
            b.ax   = {half.x, 0.0f, 0.0f};
            b.ay   = {0.0f, half.y, 0.0f};
            b.az   = {0.0f, 0.0f, half.z};
            (power ? left : right) += (power ? -1.0f : 1.0f) * (2.0f * half.x + gap);
            out.push_back(b);
        }
    return out;
}

// Draws a part: its body, and what makes it recognisable. Coordinates of its pieces run from -1 to 1 across the body.
void App::drawBody(const Body& b, uint32_t self) {
    const hw::Part* p = bench_.find(b.part);
    if (!p) return;
    const hw::Item& it = p->info();
    const float     s  = dpi_ / 96.0f;
    const V3        ux = v3d::normalize(b.ax), uy = v3d::normalize(b.ay), uz = v3d::normalize(b.az);
    const bool      hot = hoverSpot_.what == Spot::kBody && hoverSpot_.id == b.part, on = picked_ == b.part && !wirePicked_;
    const bool      held = grab_.spot.what == Spot::kBody && grab_.spot.id == b.part;
    auto            edge = [&](v3d::Mesh m, const v3d::Placement& at, bool main) {
        if (main && (hot || on || held))
            renderer_.outline(m, at, v3d::rgba(on || held ? theme::kAccent : 0xDDDDDD, 1.0f), (on || held ? 2.0f : 1.5f) * s);
        else renderer_.outline(m, at, v3d::Rgba{0.06f, 0.06f, 0.06f, 1.0f}, s);
    };
    auto box = [&](V3 lo, V3 hi, const v3d::Material& m, bool main = false) {
        const V3 c = (lo + hi) * 0.5f, h = (hi - lo) * 0.5f;
        const v3d::Placement at{v3d::frame(b.ax * h.x, b.ay * h.y, b.az * h.z, b.c + b.ax * c.x + b.ay * c.y + b.az * c.z),
                                v3d::frame(ux, uy, uz, V3{})};
        renderer_.mesh(v3d::kBox, at, m);
        edge(v3d::kBox, at, main);
    };
    auto rod = [&](float y0, float y1, float r, const v3d::Material& m, bool main = false, V3 from = V3{}) {  // along the shaft; r: of its radius
        const v3d::Placement at = v3d::between(b.c + from + b.ay * y0, b.c + from + b.ay * y1, r * v3d::length(b.ax));
        renderer_.mesh(v3d::kCylinder, at, m);
        edge(v3d::kCylinder, at, main);
    };
    V3 color = v3d::linear(it.color);
    for (int j = 0; j < 2; ++j)  // a hot winding shows, and a burnt one
        if (benchRig_.axis[j].part == b.part) {
            const hw::AxisState& a = hwState_.a[j];
            const float heat = static_cast<float>(std::clamp((a.winding - 60.0) / std::max(benchRig_.axis[j].hottest - 60.0, 1.0), 0.0, 1.2));
            color = a.burnt ? v3d::linear(0x16110F) : color * (1.0f - 0.5f * heat) + v3d::linear(0xFF2A10) * (0.5f * heat);
        }
    const v3d::Material steel = material({0.60f, 0.60f, 0.61f}, 1.0f, 0.3f, self), alu = material({0.88f, 0.89f, 0.90f}, 1.0f, 0.42f, self);
    const v3d::Material black = material(v3d::linear(0x1A1C20), 0.0f, 0.5f, self);
    const v3d::Material body  = material(color, it.type == hw::tBrushed || it.type == hw::tBrushless ? 0.75f : 0.05f, 0.42f, self);
    switch (it.kind) {
    case hw::kMotor:
        if (b.round && it.type == hw::tBrushed) {  // the gearbox in front, the can behind it, the encoder at the end
            rod(-1.0f, -0.36f, 1.0f, steel);
            rod(-0.36f, 0.8f, 0.92f, body, true);
            rod(0.8f, 1.0f, 0.86f, black);
        } else if (b.round) {
            rod(-1.0f, -0.55f, 0.8f, alu);
            rod(-0.55f, 1.0f, 1.0f, body, true);
        } else {  // a stepper: its laminated middle between two caps
            box({-1.0f, -1.0f, -1.0f}, {1.0f, -0.62f, 1.0f}, alu);
            box({-1.0f, -0.62f, -1.0f}, {1.0f, 0.62f, 1.0f}, body, true);
            box({-1.0f, 0.62f, -1.0f}, {1.0f, 1.0f, 1.0f}, alu);
        }
        break;
    case hw::kServo:
        if (b.round) {
            rod(-1.0f, -0.72f, 0.62f, alu);
            rod(-0.72f, 1.0f, 1.0f, body, true);
        } else {
            box({-1.0f, -0.86f, -1.0f}, {1.0f, 1.0f, 1.0f}, body, true);
            V3    half;
            float off = 0.0f;
            mountedSize(it, half, off);
            // The horn, on the shaft. (b.az points up at the shoulder, and along arm 1 back to it at the elbow.)
            const V3 at = uz * (bench_.jointOf(p->id) == 1 ? -off : off);
            rod(-1.0f, -0.86f, 0.72f, it.type == hw::tHobby ? material({0.85f, 0.85f, 0.85f}, 0.0f, 0.4f, self) : alu, false, at);
        }
        break;
    case hw::kPower: {
        box({-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}, body, true);
        if (it.type == hw::tLipo || it.type == hw::tNimh) {
            box({-1.02f, -0.35f, -1.0f}, {1.02f, 0.35f, 1.03f}, material(color * 1.8f + V3{0.05f, 0.05f, 0.05f}, 0.0f, 0.5f, self));  // its label
        } else {  // the terminals, and a lamp that is lit while it has a load
            box({-0.8f, -1.06f, -0.75f}, {0.4f, -1.0f, -0.1f}, black);
            v3d::Material lamp = material(v3d::linear(hwState_.volts[0] > 0.0 ? 0x45E06A : 0x2A3A2E), 0.0f, 0.5f, 0u);
            lamp.unlit         = hwState_.volts[0] > 0.0 ? 1.0f : 0.0f;
            box({0.6f, -1.05f, 0.2f}, {0.72f, -1.0f, 0.2f + 0.12f * v3d::length(b.ax) / v3d::length(b.az)}, lamp);
        }
        break;
    }
    case hw::kDriver:
        if (it.size[1] > 25.0f && it.type != hw::tBridge) {  // in a housing, with cooling fins
            box({-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 0.4f}, body, true);
            for (int k = 0; k < 5; ++k)
                box({-0.96f + 0.42f * static_cast<float>(k), -1.0f, 0.4f}, {-0.72f + 0.42f * static_cast<float>(k), 1.0f, 1.0f}, alu);
            break;
        }
        box({-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -0.6f}, body, true);
        box({-0.45f, 0.0f, -0.6f}, {0.45f, 0.75f, 1.0f}, it.size[1] > 15.0f ? alu : black);
        box({-0.85f, -0.95f, -0.6f}, {0.85f, -0.6f, 0.3f}, material(v3d::linear(0x2B62B8), 0.0f, 0.5f, self));
        break;
    case hw::kComputer: {
        box({-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -0.62f}, body, true);
        box({-0.2f, -0.3f, -0.62f}, {0.3f, 0.35f, it.type == hw::tLinux ? 0.35f : -0.1f}, black);
        box({-1.04f, 0.2f, -0.62f}, {-0.62f, 0.75f, 0.9f}, alu);  // sockets
        if (it.type == hw::tLinux) {
            box({0.55f, 0.15f, -0.62f}, {1.03f, 0.8f, 0.95f}, alu);
            box({0.55f, -0.7f, -0.62f}, {1.03f, -0.1f, 0.95f}, alu);
        }
        box({-0.55f, 0.86f, -0.62f}, {0.8f, 0.97f, -0.1f}, black);  // the pins
        box({-0.55f, -0.97f, -0.62f}, {0.8f, -0.86f, -0.1f}, black);
        const bool    lit  = sim_.time() >= hwState_.bootUntil;
        v3d::Material lamp = material(v3d::linear(lit ? 0x45E06A : 0x2A3A2E), 0.0f, 0.5f, 0u);
        lamp.unlit         = lit ? 1.0f : 0.0f;
        box({0.32f, -0.72f, -0.62f}, {0.42f, -0.55f, -0.4f}, lamp);
        break;
    }
    case hw::kSensor:
        if (b.round) {
            rod(-1.0f, 1.0f, 1.0f, body, true);
            rod(-1.05f, -1.0f, 0.45f, steel);
        } else {  // a small board with its chip
            box({-1.0f, -0.4f, -1.0f}, {1.0f, 1.0f, 1.0f}, body, true);
            box({-0.35f, -1.0f, -0.35f}, {0.35f, -0.4f, 0.35f}, black);
        }
        break;
    default: break;
    }
}

// The wires of the board as cables: along the floor before the stand; to a joint up the post, and to the elbow on along
// arm 1. Neighbours lie side by side.
void App::drawCables(uint32_t self) {
    const Rig&  g  = rig_;
    const float s1 = static_cast<float>(std::sin(sim_.state().th1)), c1 = static_cast<float>(std::cos(sim_.state().th1));
    const float L1 = static_cast<float>(sim_.params().arm[0].length), front = g.base.y - g.baseHalf.y;
    const V3    pivot{0.0f, g.y1, g.H}, along{s1, 0.0f, -c1}, across{c1, 0.0f, s1};
    const float r  = std::max(0.07f * g.u, 0.8f * dpi_ / 96.0f * camera_.pixelSize(std::max(camera_.depthOf(g.post), 1e-3f)));
    const std::vector<Body> floor = floorBodies();
    float                   deep  = front;  // the back of what is on the floor
    for (const Body& f : floor) deep = std::max(deep, f.c.y + v3d::length(f.ay));

    // Where a part is: 0 or 1 on that joint, 2 on the floor, -1 nowhere.
    auto place = [&](int id, Body& b) {
        for (const Body& f : floor)
            if (f.part == id) {
                b = f;
                return 2;
            }
        for (int j = 0; j < 2; ++j)
            if ((motorBody(j, b) && b.part == id) || (sensorBody(j, b) && b.part == id)) return j;
        return -1;
    };
    struct Cable {
        Body     from, to;
        int      joint;
        uint32_t color;
    };
    std::vector<Cable> cables;
    float              up = 0.0f, armed = 0.0f;  // how many go up the post, and along the arm
    for (const hw::Wire& w : bench_.wires) {
        if (w.out == hw::oShaft) continue;
        Cable     c;
        const int a = place(w.from, c.from), b = place(w.to, c.to);
        if (a < 0 || b < 0 || (a != 2 && b != 2)) continue;
        if (a != 2) std::swap(c.from, c.to);  // (from the floor up)
        c.joint = a != 2 ? a : b;
        c.color = portColor(w.out);
        const hw::Part* p = bench_.find(c.to.part);
        if (c.joint == 0 && p && p->info().type == hw::tImu) c.joint = 3;  // on arm 1 itself
        up += c.joint != 2;
        armed += c.joint == 1 || c.joint == 3;
        cables.push_back(c);
    }

    std::vector<V3>                    path, bent;
    std::vector<std::pair<int, float>> plugs;  // how many cables a part on the floor has so far
    auto plug = [&](const Body& b) {
        auto at = std::find_if(plugs.begin(), plugs.end(), [&](const std::pair<int, float>& q) { return q.first == b.part; });
        if (at == plugs.end()) at = plugs.insert(plugs.end(), {b.part, 0.0f});
        const float n = at->second++;
        return b.c.x + v3d::length(b.ax) * (n < 5.0f ? -0.6f + 0.3f * n : 0.75f);
    };
    float ahead = 0.0f, risen = 0.0f, onArm = 0.0f;
    std::vector<std::pair<v3d::Placement, v3d::Material>> pieces;
    for (const Cable& c : cables) {
        const float x = plug(c.from), z = std::max(r, 0.8f * c.from.c.z), deepFrom = 0.8f * v3d::length(c.from.ay);
        path.clear();
        if (c.joint == 2) {
            const float x2 = plug(c.to), y = front - 5.0f * r - 2.8f * r * ahead++;
            path = {{x, c.from.c.y - deepFrom, z}, {x, y, r}, {x2, y, r}, {x2, c.to.c.y - 0.8f * v3d::length(c.to.ay), std::max(r, 0.8f * c.to.c.z)}};
        } else {
            const float y    = std::min(deep + 3.0f * r, g.post.y - g.postHalf.y - 3.0f * r - 2.8f * r * up) + 2.8f * r * risen;
            const float edge = c.from.c.x < g.base.x ? g.base.x - g.baseHalf.x - r : g.base.x + g.baseHalf.x + r;
            const float xp = g.post.x + g.postHalf.x + r, yp = g.post.y + 2.6f * r * (risen - 0.5f * (up - 1.0f));
            ++risen;
            path = {{x, c.from.c.y + deepFrom, z}, {x, y, r}, {edge, y, r}, {edge, y, g.baseT + r}, {xp, y, g.baseT + r}, {xp, yp, g.baseT + r}};
            if (c.joint == 0) {
                const V3 end = c.to.c - V3{0.0f, 0.0f, 0.9f * v3d::length(c.to.az)};
                path.push_back({xp, yp, end.z - g.u});
                path.push_back(end);
            } else {
                const float side = 2.4f * r * (onArm++ - 0.5f * (armed - 1.0f));
                const V3    lane = V3{0.0f, g.rod1 + r, 0.0f} + across * side, end = c.to.c + c.to.az * 0.9f;
                path.push_back({xp, yp, g.H - g.blockHalf.z - 0.6f * g.u});
                path.push_back({xp, g.block.y - g.blockHalf.y - 0.3f * g.u, g.H - g.blockHalf.z});
                path.push_back(pivot + along * (1.7f * g.hubR) + lane);
                if (c.joint == 1) path.push_back(pivot + along * std::max(1.7f * g.hubR, L1 - v3d::length(c.to.az) - 1.5f * g.u) + lane);
                path.push_back(end);
            }
        }
        bent.assign(1, path.front());  // its corners cut
        for (size_t i = 1; i + 1 < path.size(); ++i) {
            const V3    in = path[i - 1] - path[i], out = path[i + 1] - path[i];
            const float a = v3d::length(in), b = v3d::length(out), cut = std::min({0.5f * g.u, 0.4f * a, 0.4f * b});
            bent.push_back(path[i] + in * (cut / std::max(a, 1e-6f)));
            bent.push_back(path[i] + out * (cut / std::max(b, 1e-6f)));
        }
        bent.push_back(path.back());
        const v3d::Material m = material(v3d::linear(c.color), 0.0f, 0.55f, self);
        for (size_t i = 1; i < bent.size(); ++i) pieces.emplace_back(v3d::between(bent[i - 1], bent[i], r), m);
    }
    renderer_.meshes(v3d::kCylinder, pieces);
}

void App::drawBenchBodies(uint32_t self1, uint32_t self2) {
    Body b;
    if (motorBody(0, b)) drawBody(b, self1);
    if (motorBody(1, b)) drawBody(b, self2);
    if (sensorBody(0, b)) drawBody(b, self1);
    if (sensorBody(1, b)) drawBody(b, self2);
    for (const Body& f : floorBodies()) drawBody(f, 0u);
}

int App::hitBody(float x, float y) const {
    if (!viewReady_ || !benchOpen_) return -1;
    const float s = dpi_ / 96.0f;
    V3          o, d;
    camera_.ray((x - canvas_.left) * s, (y - canvas_.top) * s, o, d);
    int   best    = -1;
    float nearest = 1e9f;
    auto  test    = [&](const Body& b) {
        float t0 = 0.0f, t1 = 1e9f;
        for (const V3& a : {b.ax, b.ay, b.az}) {
            const float len2 = v3d::dot(a, a);
            if (len2 <= 0.0f) return;
            const float at = v3d::dot(o - b.c, a) / len2, by = v3d::dot(d, a) / len2;  // from -1 to 1 inside
            if (std::fabs(by) < 1e-9f) {
                if (std::fabs(at) > 1.0f) return;
                continue;
            }
            const float u = (-1.0f - at) / by, v = (1.0f - at) / by;
            t0 = std::max(t0, std::min(u, v));
            t1 = std::min(t1, std::max(u, v));
        }
        if (t0 <= t1 && t0 < nearest) {
            nearest = t0;
            best    = b.part;
        }
    };
    Body b;
    for (int j = 0; j < 2; ++j) {
        if (motorBody(j, b)) test(b);
        if (sensorBody(j, b)) test(b);
    }
    for (const Body& f : floorBodies()) test(f);
    return best;
}

// Where the mouse at (x, y) points in the plane an arm swings in.
bool App::planePoint(float x, float y, float plane, double& wx, double& wy) const {
    if (!viewReady_) return false;
    const float s = dpi_ / 96.0f;
    V3          o, d;
    camera_.ray((x - canvas_.left) * s, (y - canvas_.top) * s, o, d);
    if (std::fabs(d.y) < 0.05f) return false;  // (seen edge on)
    const float t = (plane - o.y) / d.y;
    if (t <= 0.0f) return false;
    wx = o.x + t * d.x;
    wy = o.z + t * d.z - rig_.H;
    return std::isfinite(wx) && std::isfinite(wy);
}

bool App::jointPlace(int joint, D2D1_POINT_2F& at) const {
    const double th1 = sim_.state().th1, L1 = joint ? sim_.params().arm[0].length : 0.0;
    return viewReady_ && onCanvas({static_cast<float>(L1 * std::sin(th1)), rig_.y1, rig_.H - static_cast<float>(L1 * std::cos(th1))}, at);
}

int App::jointAt(float x, float y) const {
    D2D1_POINT_2F a{}, b{};
    if (!jointPlace(0, a) || !jointPlace(1, b)) return 0;
    return std::hypot(x - b.x, y - b.y) < std::hypot(x - a.x, y - a.y) ? 1 : 0;
}

// ---- The target -----------------------------------------------------------------------------------------------------
// Where the program wants the pivot, the elbow and the end of the arms on the screen, and the size of the ring there. False: it
// has no such place (the program balances, or is off).
bool App::targetPlace(D2D1_POINT_2F at[3], float& radius) const {
    const hw::Program& p   = bench_.program;
    const bool         one = benchRig_.axis[0].mounted, two = benchRig_.axis[1].mounted;
    if (!viewReady_ || !(one || two) || (p.mode != hw::mHold && p.mode != hw::mFollow)) return false;
    const Rig&   g  = rig_;
    const double L1 = params_.arm[0].length, L2 = params_.arm[1].length;
    const double th1 = one ? p.g[hw::gTarget1] * hw::kDeg : sim_.state().th1, th2 = p.g[hw::gTarget2] * hw::kDeg;
    const float  x1 = static_cast<float>(L1 * std::sin(th1)), z1 = g.H - static_cast<float>(L1 * std::cos(th1));
    const V3     tip{x1 + static_cast<float>(L2 * std::sin(th2)), g.y2, z1 - static_cast<float>(L2 * std::cos(th2))};
    if (!onCanvas({0.0f, g.y1, g.H}, at[0]) || !onCanvas({x1, g.y1, z1}, at[1])) return false;
    if (!two) at[2] = at[1];
    else if (!onCanvas(tip, at[2])) return false;
    const V3 end = two ? tip : V3{x1, g.y1, z1};
    radius       = std::max(13.0f, (two ? g.r2 : g.r1) / (dpi_ / 96.0f * camera_.pixelSize(std::max(camera_.depthOf(end), 1e-3f))) + 7.0f);
    return true;
}

// Sets the program's angles so that the arms' end goes where the mouse is.
void App::targetTo(float x, float y) {
    const bool one = benchRig_.axis[0].mounted, two = benchRig_.axis[1].mounted;
    double     wx = 0.0, wy = 0.0;
    if (!planePoint(x, y, two ? rig_.y2 : rig_.y1, wx, wy)) return;
    const double L1 = params_.arm[0].length, L2 = params_.arm[1].length;
    double*      g  = bench_.program.g;
    dp::State    now;
    now.th1 = g[hw::gTarget1] * hw::kDeg;
    now.th2 = g[hw::gTarget2] * hw::kDeg;
    dp::State to = now;
    if (!two) {
        to.th1 = std::atan2(wx, -wy);
    } else if (!one) {  // arm 1 swings: arm 2 points from its end to the mouse
        const double th1 = sim_.state().th1;
        to.th1           = th1;
        to.th2           = std::atan2(wx - L1 * std::sin(th1), -(wy + L1 * std::cos(th1)));
    } else {  // both: the elbow can be on either side of the line to the mouse; the one that is less of a change
        const double d    = std::clamp(std::hypot(wx, wy), std::fabs(L1 - L2), L1 + L2), toward = std::atan2(wx, -wy);
        const double bend = std::acos(std::clamp((d * d - L1 * L1 - L2 * L2) / (2.0 * L1 * L2), -1.0, 1.0));
        double       best = 1e9;
        for (int side = -1; side <= 1; side += 2) {
            const double q = side * bend, th1 = toward - std::atan2(L2 * std::sin(q), L1 + L2 * std::cos(q)), th2 = th1 + q;
            const double change = std::fabs(wrapAngle(th1 - now.th1)) + std::fabs(wrapAngle(th2 - now.th2));
            if (change < best) {
                best   = change;
                to.th1 = th1;
                to.th2 = th2;
            }
        }
    }
    benchWithin(to);  // (a servo has its stops)
    auto degrees = [](double a) { return std::clamp(0.5 * std::round(2.0 * wrapAngle(a) / hw::kDeg), -180.0, 180.0); };
    const double g1 = one ? degrees(to.th1) : g[hw::gTarget1], g2 = two ? degrees(to.th2) : g[hw::gTarget2];
    if (g1 == g[hw::gTarget1] && g2 == g[hw::gTarget2]) return;
    g[hw::gTarget1] = g1;
    g[hw::gTarget2] = g2;
    benchChanged();
}

// ---- The scope ----------------------------------------------------------------------------------------------------------
D2D1_RECT_F App::scopeRect() const {
    const float W = canvas_.right - canvas_.left, H = canvas_.bottom - canvas_.top;
    if (!benchOpen_ || W < 430.0f || H < 210.0f) return {};
    const float w = std::clamp(0.35f * W, 236.0f, 380.0f), h = std::clamp(0.42f * H, 128.0f, 200.0f);
    return D2D1::RectF(canvas_.left + 12.0f, canvas_.bottom - 12.0f - h, canvas_.left + 12.0f + w, canvas_.bottom - 12.0f);
}

D2D1_RECT_F App::scopeTabRect(int i) const {
    const D2D1_RECT_F r = scopeRect();
    if (!shown(r)) return {};
    const float w = std::min(62.0f, (r.right - r.left - 16.0f) / 4.0f), x = r.left + 8.0f + static_cast<float>(i) * w;
    return D2D1::RectF(x, r.top + 5.0f, x + w - 2.0f, r.top + 25.0f);
}

D2D1_RECT_F App::scopePlot() const {
    const D2D1_RECT_F r = scopeRect();
    return shown(r) ? D2D1::RectF(r.left + 40.0f, r.top + 50.0f, r.right - 12.0f, r.bottom - 21.0f) : D2D1_RECT_F{};
}

void App::drawScope() {
    const D2D1_RECT_F r = scopeRect(), plot = scopePlot();
    if (!shown(r)) return;
    fillRound(r, 8.0f, hex(theme::kChip, 0.86f));
    strokeRound(r, 8.0f, hex(theme::kLine));
    const int tab = std::clamp(scopeShows_, 0, 3);
    for (int i = 0; i < 4; ++i) {
        const D2D1_RECT_F t   = scopeTabRect(i);
        const bool        hot = hoverSpot_ == Spot{Spot::kScopeTab, i, -1};
        if (i == tab) fillRound(t, 5.0f, hex(theme::kAccent, theme::light ? 0.16f : 0.24f));
        else if (hot) fillRound(t, 5.0f, hex(theme::kInk, 0.07f));
        text(kScopeTabs[i].name, t, kFontSmallCenter, hex(i == tab || hot ? theme::kText : theme::kMuted));
    }

    // The curves: what each motor (or arm) does, and for the angles where the program wants it.
    const bool   angles = tab == 0;
    const bool   has[2] = {angles || benchRig_.axis[0].mounted, angles || benchRig_.axis[1].mounted};
    const double now = sim_.time(), tEnd = chartEnd(), tStart = tEnd - chartWindow();
    const auto   later = [](double t, const LogRow& row) { return t < row.t; };
    auto         from = std::upper_bound(log_.begin(), log_.end(), tStart, later), to = std::upper_bound(log_.begin(), log_.end(), tEnd, later);
    if (from != log_.begin()) --from;
    if (to != log_.end()) ++to;
    double turn[2] = {0.0, 0.0};  // degrees: whole turns taken off, so that an arm that has gone round is shown where it is
    if (angles && from != to) {
        double sum[2] = {0.0, 0.0};
        for (auto q = from; q != to; ++q) {
            sum[0] += q->th1;
            sum[1] += q->th2;
        }
        for (int k = 0; k < 2; ++k)
            turn[k] = 360.0 * std::round((sum[k] / static_cast<double>(to - from) / hw::kDeg - 77.0) / 360.0);  // (77: upright is +180)
    }
    auto value = [&](int k, const LogRow& q) -> double {  // k: 0, 1 the arms or motors; 2, 3 where the program wants the arms
        switch (tab) {
        case 0: {
            const double at = (k & 1 ? q.th2 : q.th1) / hw::kDeg;
            if (k < 2) return at - turn[k];
            const double ref = (k == 2 ? q.ref1 : static_cast<double>(q.ref1) + q.ref2) / hw::kDeg;
            return ref + 360.0 * std::round((at - ref) / 360.0) - turn[k - 2];
        }
        case 1:  return k ? q.u2 : q.u1;
        case 2:  return k ? q.amps2 : q.amps1;
        default: return k ? q.heat2 : q.heat1;
        }
    };
    const int  mode    = bench_.program.mode;
    const bool targets = angles && (mode == hw::mHold || mode == hw::mFollow || (mode == hw::mBalance && hwState_.phase != 1));
    auto       wanted  = [&](int k) { return k < 2 ? has[k] : targets && benchRig_.axis[k - 2].driven; };

    // The scale.
    double lo = 1e9, hi = -1e9;
    for (auto q = from; q != to; ++q)
        for (int k = 0; k < 2; ++k) {
            if (!has[k]) continue;
            const double v = value(k, *q);
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    if (lo > hi) lo = hi = tab == 3 ? hw::kRoom : 0.0;
    double step = 1.0;
    if (angles) {
        if (hi - lo > 720.0) {  // it whirls: what it does now
            const double last = from != to ? value(0, *(to - 1)) : 0.0;
            lo = last - 360.0;
            hi = last + 360.0;
        }
        static const double kSteps[] = {10.0, 15.0, 30.0, 45.0, 90.0, 180.0, 360.0};
        for (double s : kSteps) {
            step = s;
            double a = s * std::floor(lo / s + 0.04), b = s * std::ceil(hi / s - 0.04);  // (it may touch the edge)
            if (b <= a) b = a + s;
            if (b <= a + 1.5 * s) (hi - b > a - lo ? b : a) += hi - b > a - lo ? s : -s;
            if (b - a <= 4.0 * s + 1e-9 || s == 360.0) {
                lo = a;
                hi = b;
                break;
            }
        }
    } else if (tab == 3) {
        double top = std::max(50.0, hi * 1.08);
        for (int k = 0; k < 2; ++k)
            if (has[k] && hi > 0.55 * benchRig_.axis[k].hottest) top = std::max(top, 1.06 * benchRig_.axis[k].hottest);
        lo   = 20.0;
        step = niceStep((top - lo) / 4.0);
        hi   = lo + step * std::ceil((top - lo) / step - 1e-9);
    } else {
        const double most = std::max({std::fabs(lo), std::fabs(hi), 0.02}) * 1.05;
        const bool   both = lo < -0.02 * most;
        step = niceStep(most / (both ? 2.0 : 4.0));
        hi   = step * std::ceil(most / step - 1e-9);
        lo   = both ? -hi : 0.0;
    }
    const float pw = plot.right - plot.left, ph = plot.bottom - plot.top;
    auto xmap = [&](double t) { return plot.left + static_cast<float>((t - tStart) / (tEnd - tStart)) * pw; };
    auto ymap = [&](double v) { return plot.bottom - static_cast<float>((v - lo) / (hi - lo)) * ph; };
    live_ = true;  // (it all moves along)
    const int decimals = decimalsFor(step);
    for (int i = 0; i < 12; ++i) {
        const double v = lo + step * i;
        if (v > hi + 0.01 * step) break;
        const float  y     = ymap(v);
        const bool   zero  = std::fabs(v) < 1e-6 * step && lo < 0.0;
        const double label = angles && hi - lo < 361.0 ? std::remainder(v, 360.0) : v;  // (further round, whole turns count)
        line(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), hex(theme::kInk, zero ? 0.2f : 0.08f));
        text(angles ? wfmt(L"%.0f" U_DEG, std::fabs(label + 180.0) < 0.01 && hi - lo < 361.0 ? 180.0 : label) : wfmt(L"%.*f", decimals, label),
             D2D1::RectF(r.left + 2.0f, y - 9.0f, plot.left - 6.0f, y + 9.0f), kFontSmallRight, hex(theme::kMuted));
    }
    for (double t = std::ceil(tStart / 2.0) * 2.0; t <= tEnd + 1e-9; t += 2.0) {
        const float x = xmap(t);
        if (x < plot.left + 4.0f || x > plot.right - 2.0f) continue;
        line(D2D1::Point2F(x, plot.bottom), D2D1::Point2F(x, plot.bottom + 3.0f), hex(theme::kFaint));
        text(wfmt(L"%.0f s", t), D2D1::RectF(x - 24.0f, plot.bottom + 2.0f, x + 24.0f, plot.bottom + 18.0f), kFontSmallCenter, hex(theme::kMuted));
    }
    if (tab == 3)  // the most the windings stand
        for (int k = 0; k < 2; ++k) {
            const double most = benchRig_.axis[k].hottest;
            if (!has[k] || most > hi || (k == 1 && has[0] && most == benchRig_.axis[0].hottest)) continue;
            line(D2D1::Point2F(plot.left, ymap(most)), D2D1::Point2F(plot.right, ymap(most)), hex(theme::kMuted), 1.5f, dashStroke_);
        }
    const bool                 past = replay_ || scrubbing_;
    std::vector<D2D1_POINT_2F> pts;
    clip(D2D1::RectF(plot.left, plot.top - 4.0f, plot.right + 1.0f, plot.bottom + 4.0f));  // (a curve may lie a hair beyond the scale)
    for (int k = 3; k >= 0; --k) {
        if (!wanted(k)) continue;
        const uint32_t color = k & 1 ? theme::kArm2 : theme::kArm1;
        for (int part = 0; part < (past ? 2 : 1); ++part) {  // up to the moment shown, and in a replay faintly on from there
            // Each column of pixels has the least and the most of its stretch: no peak is lost.
            pts.clear();
            float  column = -1e9f, x = 0.0f, top = 0.0f, bottom = 0.0f, first = 0.0f, last = 0.0f;
            double before = 0.0;
            auto   flush = [&] {
                if (column < -1e8f) return;
                pts.push_back(D2D1::Point2F(x, first));
                if (top < std::min(first, last) - 0.4f) pts.push_back(D2D1::Point2F(x, top));
                if (bottom > std::max(first, last) + 0.4f) pts.push_back(D2D1::Point2F(x, bottom));
                if (std::fabs(last - first) > 0.4f) pts.push_back(D2D1::Point2F(x, last));
            };
            auto draw = [&] {
                flush();
                const float alpha = (k < 2 ? 1.0f : 0.75f) * (part ? 0.35f : 1.0f);
                if (pts.size() >= 2) polyline(pts, hex(color, alpha), k < 2 ? 2.0f : 1.3f, k < 2 ? plotStroke_ : dashStroke_);
                pts.clear();
                column = -1e9f;
            };
            for (auto q = from; q != to; ++q) {
                if (part == 0 ? q->t > now + 1e-9 : q->t < now - 1e-9) continue;
                const double v = value(k, *q);
                if (k >= 2 && column > -1e8f && std::fabs(v - before) > 180.0) draw();  // the short way to it is the other way round now
                before = v;
                const float px = xmap(q->t), py = std::clamp(ymap(v), plot.top - 50.0f, plot.bottom + 50.0f);
                if (std::floor(px) != column) {
                    flush();
                    column = std::floor(px);
                    x      = px;
                    top = bottom = first = py;
                }
                last   = py;
                top    = std::min(top, py);
                bottom = std::max(bottom, py);
            }
            draw();
        }
    }
    unclip();

    // What the curves are and their values: at the moment shown, or under the mouse.
    double at = now;
    if (hoverChart_ && !scrubbing_ && !snaps_.empty()) {
        at            = std::clamp(chartTimeAt(mouseX_), std::max(0.0, snaps_[0].t), replay_ ? snaps_.back().t : now);
        const float x = xmap(at);
        line(D2D1::Point2F(x, plot.top - 3.0f), D2D1::Point2F(x, plot.bottom), hex(theme::kInk, 0.35f));
    }
    if (past) {
        const float x = std::clamp(xmap(now), plot.left, plot.right);
        line(D2D1::Point2F(x, plot.top - 4.0f), D2D1::Point2F(x, plot.bottom), hex(theme::kText, 0.9f), 1.5f);
        disc(D2D1::Point2F(x, plot.top - 4.0f), 3.0f, hex(theme::kText));
    }
    auto row = std::upper_bound(log_.begin(), log_.end(), at + 1e-9, later);
    if (row != log_.begin()) {
        --row;
        float             x    = r.left + 12.0f;
        const float       y    = r.top + 27.0f;
        const LogRow      mean = at == now ? recent_ : *row;  // (a current that swings to and fro says nothing as a number)
        for (int k = 0; k < 2; ++k) {
            if (!has[k]) continue;
            double v = value(k, tab == 1 || tab == 2 ? mean : *row);
            if (angles) v = writtenAngle(v * hw::kDeg);
            const std::wstring s = std::wstring(angles ? (k ? L"arm 2  " : L"arm 1  ") : k ? L"elbow  " : L"shoulder  ") +
                                   (angles ? wfmt(L"%.1f" U_DEG, v) : tab == 3 ? wfmt(L"%.0f" U_DEG L"C", v)
                                    : wfmt(L"%.2f ", v) + kScopeTabs[tab].unit);
            line(D2D1::Point2F(x, y + 9.0f), D2D1::Point2F(x + 12.0f, y + 9.0f), hex(k ? theme::kArm2 : theme::kArm1), 2.5f);
            const float w = textWidth(s, kFontSmall);
            text(s, D2D1::RectF(x + 17.0f, y, x + 21.0f + w, y + 18.0f), kFontSmall, hex(theme::kText));
            x += 17.0f + std::max(w, angles ? 78.0f : 100.0f) + 8.0f;
        }
        const std::wstring key = targets ? L"target" : tab == 3 ? L"the most" : L"";
        if (!key.empty() && x + 24.0f + textWidth(key, kFontSmall) < r.right - 4.0f) {
            line(D2D1::Point2F(x, y + 9.0f), D2D1::Point2F(x + 14.0f, y + 9.0f), hex(theme::kMuted), 1.5f, dashStroke_);
            text(key, D2D1::RectF(x + 19.0f, y, r.right, y + 18.0f), kFontSmall, hex(theme::kMuted));
        }
    }
    live_ = false;
}

// ---- The texts ------------------------------------------------------------------------------------------------------------
// What the hardware is doing, in a word or two.
std::wstring App::benchStatus(uint32_t& color) const {
    const hw::Rig&   r = benchRig_;
    const hw::State& s = hwState_;
    color              = theme::kBad;
    for (int j = 0; j < 2; ++j)
        if (r.axis[j].mounted && s.a[j].burnt) return j ? L"THE ELBOW'S MOTOR BURNT OUT" : L"THE SHOULDER'S MOTOR BURNT OUT";
    color = theme::kWarn;
    if (!r.axis[0].mounted && !r.axis[1].mounted) return L"NO MOTOR";
    if (r.computer < 0) return L"NO COMPUTER";
    if (!r.axis[0].powered && !r.axis[1].powered) return L"NO POWER";
    for (int j = 0; j < 2; ++j)
        if (r.axis[j].mounted && s.a[j].tripped) return L"THE DRIVER IS TOO HOT";
    for (int j = 0; j < 2; ++j)  // (only without its protection)
        if (r.axis[j].mounted && s.a[j].winding > r.axis[j].hottest) return j ? L"THE ELBOW'S MOTOR OVERHEATS" : L"THE SHOULDER'S MOTOR OVERHEATS";
    if (sim_.time() < s.bootUntil) return L"STARTING UP";
    if (!r.axis[0].driven && !r.axis[1].driven) return L"NOT WIRED UP";
    color = theme::kAccent;
    switch (r.program.mode) {
    case hw::mOff:    color = theme::kMuted; return L"SWITCHED OFF";
    case hw::mManual: return L"BY HAND";
    case hw::mFollow: return L"FOLLOWING THE BEAT";
    case hw::mBalance:
        if (!r.canBalance) {
            color = theme::kWarn;
            return L"CANNOT BALANCE";
        }
        if (s.phase != 1) return L"SWINGING UP";
        color = theme::kGood;
        return L"BALANCING";
    default: break;
    }
    double off = 0.0;  // how far a joint is from where it is to be
    const double real[2] = {sim_.state().th1, sim_.state().th2};
    const double goal[2] = {r.program.g[hw::gTarget1] * hw::kDeg, r.program.g[hw::gTarget2] * hw::kDeg};
    for (int j = 0; j < 2; ++j)
        if (r.axis[j].driven) off = std::max(off, std::fabs(wrapAngle(real[j] - goal[j])));
    if (off > 3.0 * hw::kDeg) return wfmt(L"%.0f" U_DEG L" TO GO", off / hw::kDeg);
    color = theme::kGood;
    return L"HOLDING";
}

// Paused, rewound or replaying.
bool App::runBadge(std::wstring& label, std::wstring& brief, uint32_t& color) const {
    if (!paused_ && !replay_) return false;
    color = theme::kWarn;
    label = L"PAUSED  " U_DOT L"  Space to resume";
    brief = L"PAUSED";
    if (replay_ && !snaps_.empty()) {
        const double back = snaps_.back().t - sim_.time();
        if (paused_) {
            brief = wfmt(L"REWOUND %.2f s", back);
            label = brief + L"  " U_DOT L"  Space to replay";
        } else {
            color = theme::kAccent;
            brief = label = wfmt(L"REPLAY  " U_DOT L"  LIVE IN %.1f s", back);
        }
    }
    return true;
}

void App::drawBenchInfo() {
    const D2D1_RECT_F scope = scopeRect();
    const float x = canvas_.left + 16.0f, right = canvas_.right - 140.0f;
    const float column = shown(scope) ? scope.right : 0.5f * (canvas_.left + canvas_.right) - 44.0f;
    float       y      = canvas_.top + 10.0f;
    drawViewName(x, y, right);
    y += infoText(setupName(), x, y, column, 22.0f, kFontHeading, hex(theme::kText));
    if (benchRig_.supplies > 0) {
        std::wstring power = wfmt(L"%.1f V", recent_.volts) + wfmt(L"  " U_DOT L"  %.2f A", std::max(0.0f, recent_.amps)) +
                             wfmt(L"  " U_DOT L"  %.1f W", std::max(0.0f, recent_.volts * recent_.amps));
        if (focus_) power += wfmt(L"  " U_DOT L"  t = %.1f s", sim_.time());  // (the panel's clock is hidden)
        live_ = true;
        shadowText(power, D2D1::RectF(x, y, column + 60.0f, y + 18.0f), kFontBody, hex(theme::kViewText));
        live_ = false;
        y += 20.0f;
    }
    if (!findings_.empty() && findings_.front().level >= hw::kProblem) {  // what is in the way
        y += infoText(widen(findings_.front().text), x, y + 2.0f, column, 16.0f, kFontSmall, hex(theme::kWarn)) + 2.0f;
    } else if (!setupNote_.empty()) {
        y += infoText(setupNote_, x, y, column, 16.0f, kFontSmall, hex(theme::kViewText2));
    }
    drawKeys(x, y, column);

    // Where the program wants the arms: a ring to drag.
    D2D1_POINT_2F at[3];
    float         ring = 0.0f;
    if (renderError_.empty() && targetPlace(at, ring)) {
        const bool held = grab_.spot.what == Spot::kTarget, hot = held || hoverSpot_.what == Spot::kTarget;
        const D2D1_COLOR_F c = hex(theme::kAccent, hot ? 1.0f : 0.8f);
        if (benchRig_.axis[0].mounted) line(at[0], at[1], hex(theme::kAccent, hot ? 0.7f : 0.4f), 1.5f, dashStroke_);
        if (benchRig_.axis[1].mounted) {
            const float dx = at[2].x - at[1].x, dy = at[2].y - at[1].y, len = std::max(std::hypot(dx, dy), 1e-3f),
                        keep = std::max(0.0f, 1.0f - ring / len);
            line(at[1], D2D1::Point2F(at[1].x + dx * keep, at[1].y + dy * keep), hex(theme::kAccent, hot ? 0.7f : 0.4f), 1.5f, dashStroke_);
        }
        if (hot) circle(at[2], ring, hex(theme::kAccent, 0.3f), 8.0f);
        circle(at[2], ring, c, 2.5f);
        for (int k = 0; k < 4; ++k) {  // four handles: it can be moved any way
            const float a = 0.5f * v3d::kPiF * static_cast<float>(k), ca = std::cos(a), sa = std::sin(a);
            line(D2D1::Point2F(at[2].x + (ring + 3.0f) * ca, at[2].y + (ring + 3.0f) * sa),
                 D2D1::Point2F(at[2].x + (ring + 8.0f) * ca, at[2].y + (ring + 8.0f) * sa), c, 2.5f);
        }
        if (held) {
            const double* g = bench_.program.g;
            const std::wstring s = wfmt(L"%.0f" U_DEG L"  and  %.0f" U_DEG, g[hw::gTarget1], g[hw::gTarget2]);
            shadowText(s, D2D1::RectF(at[2].x + ring + 14.0f, at[2].y - 10.0f, at[2].x + ring + 200.0f, at[2].y + 10.0f), kFontKey,
                       hex(theme::kText));
        }
    }
    // While a motor or a sensor is carried: the joints it can go to.
    const int item = carriedItem();
    if (carrying() && item >= 0) {
        const int  kind = hw::kCatalogue[item].kind;
        const bool goes = kind == hw::kMotor || kind == hw::kServo || kind == hw::kSensor, over = inCanvas(mouseX_, mouseY_);
        const int  near2 = jointAt(mouseX_, mouseY_);
        for (int j = 0; j < 2 && goes; ++j) {
            D2D1_POINT_2F q{};
            if (!jointPlace(j, q)) continue;
            const bool this1 = over && near2 == j;
            disc(q, 24.0f, hex(theme::kAccent, this1 ? 0.35f : 0.12f));
            circle(q, 24.0f, hex(theme::kAccent, this1 ? 1.0f : 0.6f), this1 ? 3.0f : 1.5f);
            shadowText(j ? L"elbow" : L"shoulder", D2D1::RectF(q.x + 30.0f, q.y - 9.0f, q.x + 130.0f, q.y + 9.0f), kFontKey,
                       hex(theme::kText, this1 ? 1.0f : 0.8f));
        }
    }
    if (grab_.spot.what == Spot::kBall) {  // the mouse pulls at a ball, by a spring
        const dp::Kinematics k = dp::kinematics(sim_.model(), sim_.state());
        const bool           two = grab_.spot.id == 2;
        const dp::Vec2       c = two ? k.tip : k.joint;
        D2D1_POINT_2F        q{};
        if (onCanvas({static_cast<float>(c.x), two ? rig_.y2 : rig_.y1, rig_.H + static_cast<float>(c.y)}, q)) {
            live_ = true;
            line(q, D2D1::Point2F(mouseX_, mouseY_), hex(theme::kViewShadow, 0.5f), 4.0f, roundStroke_);
            line(q, D2D1::Point2F(mouseX_, mouseY_), hex(theme::kPull), 2.0f, dashStroke_);
            circle(D2D1::Point2F(mouseX_, mouseY_), 5.0f, hex(theme::kPull), 2.0f);
            live_ = false;
        }
    }
    drawScope();

    if (!renderError_.empty()) drawRenderError(y);
    else if (sim_.diverged())
        drawBanner(L"The numerical integration blew up", L"Make the arms heavier or the motors weaker, then press R", theme::kBad, y);
    std::wstring label, brief;
    uint32_t     color = theme::kAccent;
    float left = shown(scope) ? scope.right + 12.0f : canvas_.left + 12.0f;
    if (!sim_.diverged()) {  // a badge over the scope: the arms get everywhere else
        if (!runBadge(label, brief, color)) label = brief = benchStatus(color);
        auto        wide = [&](const std::wstring& s) { return std::max(s.size() > 20 ? 236.0f : 176.0f, textWidth(s, kFontBadge) + 36.0f); };
        const float most = column - canvas_.left - 12.0f, bottom = shown(scope) ? scope.top - 8.0f : canvas_.bottom - 12.0f;
        if (wide(label) > most) label = brief;
        const D2D1_RECT_F pill = D2D1::RectF(canvas_.left + 12.0f, bottom - 26.0f, canvas_.left + 12.0f + std::min(wide(label), most), bottom);
        if (pill.top > y + 2.0f) {
            drawPill(pill, label, color);
            if (!shown(scope)) left = pill.right + 12.0f;
        }
    }
    const bool         aims = ring > 0.0f && renderError_.empty();
    const std::wstring dot = L"  " U_DOT L"  ", ball = paused_ ? L"drag a ball: put it somewhere" : L"drag a ball: pull at it";
    const std::wstring hint = (aims ? L"Drag the ring: the arm follows" + dot + L"Ctrl+" + ball : L"D" + ball.substr(1)) + dot + L"elsewhere: orbit" +
                              (aims ? std::wstring() : dot + L"Shift+drag: pan") + (focus_ ? dot + L"Tab: the panel" : std::wstring()) + dot +
                              L"H help";
    if (canvas_.right - 16.0f - textWidth(hint, kFontSmallRight) > left)
        shadowText(hint, D2D1::RectF(left, canvas_.bottom - 26.0f, canvas_.right - 16.0f, canvas_.bottom - 8.0f), kFontSmallRight,
                   hex(theme::kViewText2));
}

}  // namespace dpapp
