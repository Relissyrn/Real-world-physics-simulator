// =============================================================================
//  viewport3d.hpp  -  3D viewport of the double pendulum simulator (Direct3D 11)
// =============================================================================
//  Draws the pendulum's world in three dimensions, in the style of Blender's 3D
//  viewport: a neutral gray background, a floor grid with red and green axis
//  lines that fades into the distance, thin dark outlines around the objects,
//  and soft shadows. Metal parts reflect a photo studio around them, sharply
//  where polished and blurred where brushed; painted parts are lit as in
//  Blender's solid view.
//
//    V3, M4     vectors and matrices: metres, Z up, right-handed (as in Blender)
//    Camera     a turntable camera around a target, perspective or orthographic
//    Renderer   draws shaded meshes, outlines, the grid and smooth lines into a
//               multisampled target the size of the viewport, then resolves it
//               and copies it into the window's back buffer, where Direct2D draws
//               the 2D interface on top
//
//  The shaders are compiled at start-up by d3dcompiler_47.dll, which is part of
//  Windows 10 and 11, so there is still nothing to install.
// =============================================================================
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "d3d11.lib")
#endif

namespace v3d {

constexpr float kPiF = 3.14159265358979f;

// ---- Vectors and matrices -------------------------------------------------------------------
struct V3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    constexpr V3() = default;
    constexpr V3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
};
inline V3    operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3    operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3    operator-(V3 a) { return {-a.x, -a.y, -a.z}; }
inline V3    operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline V3    operator*(float k, V3 a) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3    cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3    normalize(V3 a) {
    const float l = length(a);
    return l > 0.0f ? a * (1.0f / l) : V3{};
}

struct V4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

// A colour with alpha. Lines and outlines take sRGB colours, as they appear on screen.
struct Rgba {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
};

// The sRGB colour 0xRRGGBB, as it is shown on screen.
inline V3 srgb(uint32_t rgb) {
    return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f};
}
// The same colour in linear light, for shaded materials.
inline V3 linear(uint32_t rgb) {
    const V3 c = srgb(rgb);
    return {std::pow(c.x, 2.2f), std::pow(c.y, 2.2f), std::pow(c.z, 2.2f)};
}
inline Rgba rgba(uint32_t rgb, float alpha) {
    const V3 c = srgb(rgb);
    return {c.x, c.y, c.z, alpha};
}

// A 4x4 matrix stored by rows. It acts on column vectors, p' = M p (HLSL reads it as row_major).
struct M4 {
    float m[4][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
};

inline M4 operator*(const M4& a, const M4& b) {
    M4 r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    return r;
}

inline V4 operator*(const M4& a, const V4& v) {
    V4 r;
    r.x = a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z + a.m[0][3] * v.w;
    r.y = a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z + a.m[1][3] * v.w;
    r.z = a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z + a.m[2][3] * v.w;
    r.w = a.m[3][0] * v.x + a.m[3][1] * v.y + a.m[3][2] * v.z + a.m[3][3] * v.w;
    return r;
}

// The affine map from local (x, y, z) to origin + x ax + y ay + z az.
inline M4 frame(V3 ax, V3 ay, V3 az, V3 origin) {
    M4 r;
    const V3 col[4] = {ax, ay, az, origin};
    for (int c = 0; c < 4; ++c) {
        r.m[0][c] = col[c].x;
        r.m[1][c] = col[c].y;
        r.m[2][c] = col[c].z;
    }
    return r;
}

// Two unit vectors a, b perpendicular to the unit vector d, with (a, b, d) right-handed.
inline void perpendiculars(V3 d, V3& a, V3& b) {
    const V3 helper = std::fabs(d.z) < 0.9f ? V3{0.0f, 0.0f, 1.0f} : V3{1.0f, 0.0f, 0.0f};
    a = normalize(cross(helper, d));
    b = cross(d, a);
}

// Where a mesh goes: its transform, and the rotation that turns its normals.
struct Placement {
    M4 world, rot;
};
// The unit sphere, scaled to radius r and centred on c.
inline Placement sphereAt(V3 c, float r) { return {frame({r, 0.0f, 0.0f}, {0.0f, r, 0.0f}, {0.0f, 0.0f, r}, c), M4{}}; }
// The cube from -1 to 1, scaled to the half sizes h and centred on c.
inline Placement boxAt(V3 c, V3 h) { return {frame({h.x, 0.0f, 0.0f}, {0.0f, h.y, 0.0f}, {0.0f, 0.0f, h.z}, c), M4{}}; }
// A mesh along local z from 0 to 1 (cylinder, cone), stretched from a to b with radius r.
inline Placement between(V3 a, V3 b, float r) {
    const V3    d   = b - a;
    const float len = length(d);
    const V3    dir = len > 1e-9f ? d * (1.0f / len) : V3{0.0f, 0.0f, 1.0f};
    V3 p, q;
    perpendiculars(dir, p, q);
    return {frame(p * r, q * r, dir * len, a), frame(p, q, dir, V3{})};
}

// ---- Camera ----------------------------------------------------------------------------------
// A turntable camera, as in Blender: it orbits a target point and keeps the world's Z axis up.
struct Camera {
    float yaw   = 0.0f;  // rad: 0 looks along +Y (Blender's front view); positive moves the eye towards +X
    float pitch = 0.0f;  // rad: positive looks down from above; +-pi/2 is straight down or up
    float dist  = 5.0f;  // m from the target; orthographic views use it for their scale, as Blender does
    V3    target;
    bool  ortho = false;
    float fovY  = 0.6f;  // rad, vertical field of view

    // Set by update().
    int   width = 1, height = 1;                     // viewport, pixels
    V3    eye, right{1.0f, 0.0f, 0.0f}, up{0.0f, 0.0f, 1.0f}, back{0.0f, -1.0f, 0.0f};  // back points at the eye
    float tanX = 1.0f, tanY = 1.0f;                  // half extents of the view: tangents, or metres if orthographic
    float nearZ = 0.1f, farZ = 100.0f;
    M4    view, proj, viewProj;

    void update(int w, int h) {
        width  = std::max(1, w);
        height = std::max(1, h);
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const float cp = std::cos(pitch), sp = std::sin(pitch), cy = std::cos(yaw), sy = std::sin(yaw);
        back  = {cp * sy, -cp * cy, sp};
        right = {cy, sy, 0.0f};
        up    = normalize(cross(back, right));
        eye   = target + back * dist;
        const float t = std::tan(0.5f * fovY);
        tanY = ortho ? dist * t : t;
        tanX = tanY * aspect;
        if (ortho) {  // the clip range reaches behind the eye: an orthographic view has no vanishing point
            farZ  = 20.0f * dist + 100.0f;
            nearZ = -farZ;
        } else {
            nearZ = std::clamp(0.01f * dist, 0.001f, 1.0f);
            farZ  = std::max(80.0f * dist, 50.0f);
        }
        view = M4{};
        const V3 axes[3] = {right, up, back};
        for (int r = 0; r < 3; ++r) {
            view.m[r][0] = axes[r].x;
            view.m[r][1] = axes[r].y;
            view.m[r][2] = axes[r].z;
            view.m[r][3] = -dot(axes[r], eye);
        }
        proj = M4{};
        proj.m[0][0] = 1.0f / tanX;
        proj.m[1][1] = 1.0f / tanY;
        if (ortho) {
            proj.m[2][2] = 1.0f / (nearZ - farZ);
            proj.m[2][3] = nearZ / (nearZ - farZ);
        } else {  // depth 0 at the near plane, 1 at the far plane, as Direct3D expects
            proj.m[2][2] = farZ / (nearZ - farZ);
            proj.m[2][3] = nearZ * farZ / (nearZ - farZ);
            proj.m[3][2] = -1.0f;
            proj.m[3][3] = 0.0f;
        }
        viewProj = proj * view;
    }

    // Distance of p in front of the eye, along the view direction.
    float depthOf(V3 p) const { return dot(eye - p, back); }
    // World size of one pixel at a depth (the same at any depth when orthographic).
    float pixelSize(float depth) const {
        return 2.0f * tanY / static_cast<float>(height) * (ortho ? 1.0f : depth);
    }
    // Viewport pixel of p (x right, y down); false if p is behind the eye.
    bool project(V3 p, float& sx, float& sy) const {
        const V4 c = viewProj * V4{p.x, p.y, p.z, 1.0f};
        if (c.z < 0.0f || c.w <= 0.0f) return false;
        sx = (c.x / c.w * 0.5f + 0.5f) * static_cast<float>(width);
        sy = (0.5f - c.y / c.w * 0.5f) * static_cast<float>(height);
        return true;
    }
    // The ray through a viewport pixel.
    void ray(float sx, float sy, V3& origin, V3& dir) const {
        const float nx = sx / static_cast<float>(width) * 2.0f - 1.0f, ny = 1.0f - sy / static_cast<float>(height) * 2.0f;
        const V3    side = right * (nx * tanX) + up * (ny * tanY);
        if (ortho) {
            origin = eye + side;
            dir    = -back;
        } else {
            origin = eye;
            dir    = normalize(side - back);
        }
    }
};

// ---- What a frame shows ----------------------------------------------------------------------------
enum Mesh {
    kSphere,    // radius 1
    kTube,      // radius 1, z from 0 to 1, open ends (rods: their ends are hidden in balls and hubs)
    kCylinder,  // radius 1, z from 0 to 1, closed ends
    kBox,       // -1 to 1
    kCone,      // base radius 1 at z = 0, tip at z = 1
    kMeshCount
};

struct Material {
    V3       color{0.6f, 0.6f, 0.6f};  // linear RGB: a paint's colour, or what a metal reflects
    float    metallic  = 0.0f;
    float    roughness = 0.5f;         // 0 mirror-polished .. 1 matte
    float    unlit     = 0.0f;         // 1: plain colour, no shading
    uint32_t selfMask  = 0;            // shadow casters (bits) that do not shade this surface: the object itself
    // Gloss paint on a sphere, between two latitudes about paintAxis (a unit vector): where the sine
    // of the latitude lies between paintFrom and paintTo (-0.3 .. 0.3: a band round the equator;
    // -1 .. -0.5: a cap; equal: no paint).
    V3    paintAxis{};
    float paintFrom = 0.0f, paintTo = 0.0f;
    V3    paintColor{};  // linear RGB
    float paintRoughness = 0.3f;
};

// A capsule that casts a soft shadow: segment a-b with radius r (a sphere when a == b).
struct Capsule {
    V3    a, b;
    float r = 0.0f;
};
constexpr int kMaxCasters = 12;

struct GridSpec {
    bool background = false;   // a plane through the origin behind everything (side views); else the floor, z = 0
    V3   u{1.0f, 0.0f, 0.0f};  // the plane's axes
    V3   v{0.0f, 1.0f, 0.0f};
    Rgba uColor, vColor;       // the axis lines along u (where v = 0) and along v (where u = 0)
};

struct FrameInputs {
    V3      bgTop{0.24f, 0.24f, 0.24f}, bgBottom{0.17f, 0.17f, 0.17f};  // sRGB
    V3      keyDir{0.0f, 0.0f, 1.0f};  // towards the key light, which casts the shadows
    float   keyIntensity   = 0.8f;
    float   shadowStrength = 0.5f;     // darkening of the floor in full shadow
    Capsule casters[kMaxCasters];
    int     casterCount = 0;
    float   aoRect[4]   = {0.0f, 0.0f, 0.0f, 0.0f};  // footprint on the floor (x0, y0, x1, y1) that shades its surroundings
    float   aoReach = 0.0f, aoStrength = 0.0f;
    // Contact shading where parts meet: a thin dark line on the floor at the footprint's edge, and its
    // sides darkening towards the floor (reach and strength); and around the foot of a post standing on
    // it (the post's footprint, the height it stands at, how far up and out it reaches, strength).
    float   edgeReach = 0.0f, edgeStrength = 0.0f;
    float   footRect[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float   footZ = 0.0f, footReach = 0.0f, footStrength = 0.0f;
    GridSpec grid;
};

// A point of a polyline: position, colour (sRGB with alpha) and width in pixels.
struct LinePoint {
    V3    p;
    Rgba  color;
    float width = 1.0f;
};

// ---- Shaders ----------------------------------------------------------------------------------------
inline constexpr char kShaderSource[] = R"hlsl(
cbuffer Frame : register(b0)
{
    row_major float4x4 viewProj;
    float4 eyeOrtho;     // eye; w = 1 for an orthographic view
    float4 rightTanX;    // camera right; w = half width of the view (tangent, or metres if orthographic)
    float4 upTanY;       // camera up; w = half height of the view
    float4 backPx;       // towards the eye; w = world size of a pixel at unit depth (orthographic: anywhere)
    float4 viewport;     // x, y, width, height in pixels
    float4 key;          // towards the key light; w = its intensity
    float4 targetDist;   // the view's target; w = its distance from the eye
    float4 gridU;        // grid plane axis u; w = 1 for a background grid
    float4 gridV;        // grid plane axis v
    float4 gridN;        // grid plane normal; w = darkening of the floor in full shadow
    float4 colorU;       // axis line along u (v = 0): sRGB, alpha
    float4 colorV;       // axis line along v (u = 0)
    float4 bgTop;        // background, sRGB
    float4 bgBottom;
    float4 aoRect;       // footprint (x0, y0, x1, y1) that shades the floor around it
    float4 aoParams;     // x = reach of that contact shadow, y = its strength, z = number of shadow casters,
                         // w = reach of the contact line at the footprint's edge
    float4 footRect;     // footprint of a post standing on it (x0, y0, x1, y1)
    float4 footParams;   // x = height the post stands at, y = reach of its shading, z = strength,
                         // w = strength of the contact line
    float4 casterA[12];  // capsules: end a, w = radius
    float4 casterB[12];  // end b
};

struct ObjectData
{
    row_major float4x4 world_;
    row_major float4x4 rot_;   // the rotation in world: turns normals and outline offsets
    float4 albedo_;            // linear RGB (outlines: sRGB); a = opacity
    float4 material_;          // x = metallic, y = roughness, z = unlit, w = outline width in pixels (0: none)
    float4 extra_;             // x = shadow casters that do not shade this object (bit mask), y = paint: mid latitude
    float4 paint_;             // paint on a sphere: xyz = the axis of its latitudes, w = half its range (sines; 0: none)
    float4 paintColor_;        // linear RGB, w = roughness
};

// One object, or the instances of one drawn together (see-through copies); each shader stage
// starts by taking its own.
cbuffer Object : register(b1)
{
    ObjectData objects[64];
};
static ObjectData obj;
#define world      obj.world_
#define rot        obj.rot_
#define albedo     obj.albedo_
#define material   obj.material_
#define extra      obj.extra_
#define paint      obj.paint_
#define paintColor obj.paintColor_

struct MeshIn  { float3 pos : POSITION; float3 nrm : NORMAL; float3 hull : TEXCOORD0; };
struct MeshOut { float4 pos : SV_Position; float3 wpos : TEXCOORD0; float3 wnrm : TEXCOORD1; nointerpolation uint id : TEXCOORD2; };

// Outlines are the mesh grown by a few pixels and drawn inside out (back faces only), so only the
// rim around the object shows. The hull offsets keep the grown mesh closed at sharp edges.
MeshOut vsMesh(MeshIn i, uint id : SV_InstanceID)
{
    obj = objects[id];
    MeshOut o;
    o.id = id;
    float3 wp = mul(world, float4(i.pos, 1.0)).xyz;
    float3x3 r = (float3x3)rot;
    o.wnrm = mul(r, i.nrm);
    if (material.w > 0.0)
    {
        float depth = eyeOrtho.w > 0.5 ? 1.0 : max(dot(wp - eyeOrtho.xyz, -backPx.xyz), 1e-4);
        wp += mul(r, i.hull) * (material.w * backPx.w * depth);
    }
    o.wpos = wp;
    o.pos = mul(viewProj, float4(wp, 1.0));
    return o;
}

// Soft shadow of the key light at p cast by a capsule. The penumbra widens with the distance from
// the occluder, so a shadow is sharp where an object nearly touches the floor and soft far below it.
float capsuleShadow(float3 p, float3 L, float3 a, float3 b, float r)
{
    float3 ab = b - a;
    float3 w0 = p - a;
    float c = dot(ab, ab);
    float s = 0.0;
    if (c > 1e-12)
    {
        float lb = dot(L, ab);
        float den = c - lb * lb;
        s = den > 1e-6 * c ? saturate((dot(ab, w0) - lb * dot(L, w0)) / den) : 0.0;
    }
    float t = max(dot(a + s * ab - p, L), 0.0);
    if (c > 1e-12) s = saturate(dot(p + t * L - a, ab) / c);
    float d = length(p + t * L - (a + s * ab));
    float pen = 0.004 + 0.05 * t;
    float peak = saturate(r / pen);   // a thin occluder far away only dims the light
    return peak * (1.0 - smoothstep(-1.0, 1.0, (d - r) / pen));
}

float keyVisibility(float3 p, uint skip)
{
    float vis = 1.0;
    int n = (int)aoParams.z;
    [loop] for (int i = 0; i < n; ++i)
    {
        if (((skip >> (uint)i) & 1u) == 0u)
            vis *= 1.0 - capsuleShadow(p, key.xyz, casterA[i].xyz, casterB[i].xyz, casterA[i].w);
    }
    return vis;
}

// Light that reaches a surface where parts meet, from 0 (none) to 1: a footprint's sides darken
// towards the floor, and the plate and the post darken where the post stands on it. Faked from the
// distances, as Blender's ambient occlusion would show it.
float contactOcclusion(float3 p, float3 N)
{
    float occ = 1.0 - footParams.w * saturate(1.0 - abs(N.z)) * (1.0 - smoothstep(0.0, aoParams.w, p.z));
    float2 q = abs(p.xy - 0.5 * (footRect.xy + footRect.zw)) - 0.5 * (footRect.zw - footRect.xy);
    float d = max(length(max(q, 0.0)) + min(max(q.x, q.y), 0.0), 0.0);  // from the post, across
    float h = p.z - footParams.x;                                           // and up
    if (h > -1e-3)
    {
        float k = 1.0 - saturate((d + max(h, 0.0)) / footParams.y);
        occ *= 1.0 - footParams.z * k * k;
    }
    return occ;
}

// ---- Materials: metals and gloss paints in a photo studio ----
// What surfaces reflect, by world direction: a dark grey floor, light walls that meet it at the
// horizon and dim toward the ceiling (so polished steel shows a horizon, as a chrome ball does), a
// large softbox up where the key light is (the light that casts the shadows), a tall strip light
// standing on the right and a dim panel low on the left. A rough surface sees it blurred: `blur` is
// about the angle (rad) its reflection smears over.

// A box of half width a, blurred by a box of half width w.
float boxBlur(float x, float a, float w)
{
    return saturate((min(x + w, a) - max(x - w, -a)) / (2.0 * w));
}

// A rectangular light seen in direction c, its edges level and upright; halfTan: its half sizes.
float softbox(float3 d, float3 c, float2 halfTan, float blur)
{
    float3 h = normalize(float3(-c.y, c.x + 1e-5, 0.0));
    float3 v = cross(c, h);
    float z = dot(d, c);
    float2 p = float2(dot(d, h), dot(d, v)) / max(z, 0.05);
    return boxBlur(p.x, halfTan.x, blur) * boxBlur(p.y, halfTan.y, blur) * saturate(z * 6.0);
}

float3 studio(float3 d, float blur, float keyVis)
{
    float z = d.z;
    float3 floorC = float3(0.18, 0.18, 0.185) * lerp(0.55, 1.0, saturate(1.0 + 1.5 * z));
    float3 wallC = lerp(float3(0.50, 0.50, 0.51), float3(0.26, 0.26, 0.27), smoothstep(0.0, 0.9, z));
    float3 c = lerp(floorC, wallC, smoothstep(-0.015 - blur, 0.015 + blur, z));
    c += 4.0 * keyVis * softbox(d, key.xyz, float2(0.45, 0.32), blur);
    c += 2.2 * softbox(d, float3(0.92, 0.39, 0.0), float2(0.06, 0.9), blur);
    c += 0.6 * softbox(d, normalize(float3(-0.95, -0.26, 0.15)), float2(0.55, 0.22), blur);
    return c;
}

// How much of the studio a surface reflects, averaged over its roughness (Karis's fit of the
// split-sum integral).
float3 envBRDF(float3 F0, float rough, float nv)
{
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    float4 r = rough * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    float2 ab = float2(-1.04, 1.04) * a004 + r.zw;
    return F0 * ab.x + ab.y;
}

// Paints are lit as in Blender's solid view: a key light that casts the shadows, a fill light that
// follows the view and sky light from above. Metals have no colour of their own: they show the
// studio, blurred by their roughness; paints show it faintly in their gloss.
float4 psMesh(MeshOut i) : SV_Target
{
    obj = objects[i.id];
    float3 N = normalize(i.wnrm);
    float3 V = eyeOrtho.w > 0.5 ? backPx.xyz : normalize(eyeOrtho.xyz - i.wpos);
    float3 base = albedo.rgb;
    float metal = material.x;
    float rough = material.y;
    // Paint on a ball, between two latitudes (none when paint.w is 0), its edges smoothed over a pixel.
    float t = dot(N, paint.xyz) - extra.y;
    float aa = max(fwidth(t), 1e-4);
    float painted = (1.0 - smoothstep(paint.w - aa, paint.w + aa, abs(t))) * step(1e-6, paint.w);
    base = lerp(base, paintColor.rgb, painted);
    metal *= 1.0 - painted;
    rough = lerp(rough, paintColor.w, painted);
    // Where the surface turns a lot within a pixel (small balls, thin rods), its reflection is
    // blurred to match, so it does not sparkle as it moves (Tokuyoshi and Kaplanyan's filtering).
    float3 dx = ddx(N), dy = ddy(N);
    float a = sqrt(saturate(rough * rough * rough * rough + min(0.5 * (dot(dx, dx) + dot(dy, dy)), 0.18)));
    rough = sqrt(a);

    float vis = keyVisibility(i.wpos + N * 0.0005, (uint)extra.x);
    float ndl = saturate(dot(N, key.xyz));
    float3 Lf = normalize(backPx.xyz + upTanY.xyz * 0.5 - rightTanX.xyz * 0.35);
    float fill = saturate(dot(N, Lf) * 0.8 + 0.2) * 0.4;
    float sky = lerp(0.06, 0.2, 0.5 + 0.5 * N.z);
    float occ = contactOcclusion(i.wpos, N);
    float3 diffuse = base * ((sky + fill) * occ + ndl * key.w * vis * lerp(1.0, occ, 0.5));
    float nv = saturate(dot(N, V));
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), base, metal);
    float3 env = studio(reflect(-V, N), 0.012 + 1.3 * a, vis) * lerp(0.7, 1.0, vis) * occ;
    float3 c = diffuse * (1.0 - metal) + env * envBRDF(F0, rough, nv);
    c = lerp(c, base, material.z);
    return float4(pow(saturate(c), 1.0 / 2.2), albedo.a);
}

float4 psFlat(MeshOut i) : SV_Target
{
    obj = objects[i.id];
    return albedo;
}

// A triangle that covers the viewport.
float4 vsFull(uint id : SV_VertexID) : SV_Position
{
    float2 p = float2(float((id << 1) & 2u), float(id & 2u));
    return float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
}

float4 psBackground(float4 sv : SV_Position) : SV_Target
{
    float2 uv = (sv.xy - viewport.xy) / viewport.zw;
    float3 c = lerp(bgTop.rgb, bgBottom.rgb, uv.y);
    float2 d = uv - 0.5;
    c *= 1.0 - 0.2 * dot(d, d);
    return float4(c, 1.0);
}

// Coverage of the lines of a grid with the given spacing, about 1 px wide. A level fades out as its
// cells shrink on screen, so the grid never turns into a moire pattern.
float gridLevel(float2 uv, float spacing)
{
    float2 c = uv / spacing;
    float2 fw = max(fwidth(c), float2(1e-6, 1e-6));
    float2 d = abs(frac(c + 0.5) - 0.5) / fw;
    float cover = saturate(1.0 - min(d.x, d.y));
    float cell = 1.0 / max(fw.x, fw.y);
    return cover * saturate((cell - 6.0) / 18.0);
}

float axisLine(float v)
{
    return saturate(1.35 - abs(v) / max(fwidth(v), 1e-6));
}

// The grid and the shadows on the floor. Every pixel's view ray meets the plane analytically, so
// the floor has no edge; the depth written is the plane's, so objects hide it correctly.
float4 psGrid(float4 sv : SV_Position, out float depth : SV_Depth) : SV_Target
{
    float2 ndc = (sv.xy - viewport.xy) / viewport.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float3 side = rightTanX.xyz * (ndc.x * rightTanX.w) + upTanY.xyz * (ndc.y * upTanY.w);
    float3 ro = eyeOrtho.xyz;
    float3 rd = -backPx.xyz;
    if (eyeOrtho.w > 0.5) ro += side; else rd = normalize(rd + side);
    float3 n = gridN.xyz;
    float dn = dot(rd, n);
    if (abs(dn) < 1e-7) dn = 1e-7;
    float t = -dot(ro, n) / dn;
    float3 p = ro + rd * t;
    bool background = gridU.w > 0.5;
    float4 clip = mul(viewProj, float4(p, 1.0));
    depth = background ? 1.0 : saturate(clip.z / clip.w);

    float2 uv = float2(dot(p, gridU.xyz), dot(p, gridV.xyz));
    float g = max(max(gridLevel(uv, 0.01) * 0.22, gridLevel(uv, 0.1) * 0.36),
                  max(gridLevel(uv, 1.0) * 0.58, gridLevel(uv, 10.0) * 0.72));
    float au = axisLine(uv.y) * colorU.a;
    float av = axisLine(uv.x) * colorV.a;
    float fade = 1.0;
    if (!background)
    {
        float scale = eyeOrtho.w > 0.5 ? upTanY.w : targetDist.w;
        fade = 1.0 - smoothstep(1.0 * scale, 4.0 * scale, length(p - targetDist.xyz));
    }
    // Premultiplied colour: grid lines, then the axis lines over them.
    float a = g * fade;
    float3 col = float3(0.52, 0.52, 0.52) * a;
    au *= fade;
    col = colorU.rgb * au + col * (1.0 - au);
    a = au + a * (1.0 - au);
    av *= fade;
    col = colorV.rgb * av + col * (1.0 - av);
    a = av + a * (1.0 - av);
    if (gridN.w > 0.0)   // the floor: shadows, and the contact shadow around the base
    {
        float sh = (1.0 - keyVisibility(p, 0u)) * gridN.w;
        float2 cen = 0.5 * (aoRect.xy + aoRect.zw);
        float2 q = abs(p.xy - cen) - 0.5 * (aoRect.zw - aoRect.xy);
        float sdf = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
        float ao = aoParams.y * (1.0 - smoothstep(0.0, aoParams.x, sdf));
        float edge = 1.0 - saturate(sdf / (2.5 * aoParams.w));  // the line where the plate meets the floor
        ao = 1.0 - (1.0 - ao) * (1.0 - footParams.w * edge * edge);
        sh = 1.0 - (1.0 - sh) * (1.0 - ao);
        col *= 1.0 - sh;
        a = 1.0 - (1.0 - a) * (1.0 - sh);
    }
    if (!background && (t <= 0.0 || clip.z > clip.w)) discard;   // above the horizon, or beyond the far plane
    return float4(col, a);
}

// Lines arrive as screen-space strips, built on the CPU, with the distance from the centre line
// in pixels: the edges fade over one pixel, so lines of any width are smooth.
struct LineIn  { float4 pos : POSITION; float4 col : COLOR; float2 edge : TEXCOORD0; };
struct LineOut { float4 pos : SV_Position; float4 col : COLOR; noperspective float2 edge : TEXCOORD0; };

LineOut vsLine(LineIn i)
{
    LineOut o;
    o.pos = i.pos;
    o.col = i.col;
    o.edge = i.edge;
    return o;
}

float4 psLine(LineOut i) : SV_Target
{
    float cover = saturate(i.edge.y + 0.5 - abs(i.edge.x));
    return float4(i.col.rgb, i.col.a * cover);
}
)hlsl";

// ---- Meshes ---------------------------------------------------------------------------------------
namespace detail {

template <class T>
void release(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

inline void set4(float* d, V3 v, float w) {
    d[0] = v.x;
    d[1] = v.y;
    d[2] = v.z;
    d[3] = w;
}

// Each vertex has a position, a normal and a hull offset: the direction the outline grows it.
// The offsets of vertices at the same place agree, so a grown mesh stays closed at sharp edges.
struct MeshVertex {
    float p[3], n[3], h[3];
};

struct MeshBuilder {
    std::vector<MeshVertex> v;
    std::vector<uint16_t>   i;
    uint16_t vert(V3 p, V3 n, V3 h) {
        v.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {h.x, h.y, h.z}});
        return static_cast<uint16_t>(v.size() - 1);
    }
    // Counter-clockwise seen from outside.
    void tri(int a, int b, int c) {
        i.push_back(static_cast<uint16_t>(a));
        i.push_back(static_cast<uint16_t>(b));
        i.push_back(static_cast<uint16_t>(c));
    }
};

inline void buildSphere(MeshBuilder& b, int segs, int rings) {
    for (int j = 0; j <= rings; ++j) {
        const float th = kPiF * static_cast<float>(j) / static_cast<float>(rings);
        for (int k = 0; k <= segs; ++k) {
            const float ph = 2.0f * kPiF * static_cast<float>(k) / static_cast<float>(segs);
            const V3    p{std::sin(th) * std::cos(ph), std::sin(th) * std::sin(ph), std::cos(th)};
            b.vert(p, p, p);
        }
    }
    for (int j = 0; j < rings; ++j)
        for (int k = 0; k < segs; ++k) {
            const int v00 = j * (segs + 1) + k, v01 = v00 + 1, v10 = v00 + segs + 1, v11 = v10 + 1;
            b.tri(v00, v10, v11);
            b.tri(v00, v11, v01);
        }
}

// A cylinder's side; with `capped`, its hull offsets also point along the axis, to meet the end caps'.
inline void buildTube(MeshBuilder& b, int segs, bool capped) {
    const int first = static_cast<int>(b.v.size());
    for (int k = 0; k <= segs; ++k) {
        const float ph = 2.0f * kPiF * static_cast<float>(k) / static_cast<float>(segs);
        const V3    n{std::cos(ph), std::sin(ph), 0.0f};
        b.vert({n.x, n.y, 0.0f}, n, {n.x, n.y, capped ? -1.0f : 0.0f});
        b.vert({n.x, n.y, 1.0f}, n, {n.x, n.y, capped ? 1.0f : 0.0f});
    }
    for (int k = 0; k < segs; ++k) {
        const int b0 = first + 2 * k, t0 = b0 + 1, b1 = b0 + 2, t1 = b0 + 3;
        b.tri(b0, b1, t1);
        b.tri(b0, t1, t0);
    }
}

inline void buildCylinder(MeshBuilder& b, int segs) {
    buildTube(b, segs, true);
    for (int end = 0; end < 2; ++end) {
        const float z = static_cast<float>(end), s = end ? 1.0f : -1.0f;
        const int   centre = b.vert({0.0f, 0.0f, z}, {0.0f, 0.0f, s}, {0.0f, 0.0f, s});
        const int   rim    = static_cast<int>(b.v.size());
        for (int k = 0; k <= segs; ++k) {
            const float ph = 2.0f * kPiF * static_cast<float>(k) / static_cast<float>(segs);
            b.vert({std::cos(ph), std::sin(ph), z}, {0.0f, 0.0f, s}, {std::cos(ph), std::sin(ph), s});
        }
        for (int k = 0; k < segs; ++k) {
            if (end) b.tri(centre, rim + k, rim + k + 1);
            else b.tri(centre, rim + k + 1, rim + k);
        }
    }
}

inline void buildBox(MeshBuilder& b) {
    // Each face: its normal n and axes u, v with u x v = n. The hull offset of a corner is the corner
    // itself, so the outline grows every face by the same amount.
    const V3 faces[6][3] = {
        {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},  {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},  {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
    };
    for (const auto& f : faces) {
        const V3  n = f[0], u = f[1], v = f[2];
        const V3  c[4] = {n - u - v, n + u - v, n + u + v, n - u + v};
        const int first = static_cast<int>(b.v.size());
        for (const V3& p : c) b.vert(p, n, p);
        b.tri(first, first + 1, first + 2);
        b.tri(first, first + 2, first + 3);
    }
}

inline void buildCone(MeshBuilder& b, int segs) {
    const float s = std::sqrt(0.5f);
    for (int k = 0; k < segs; ++k) {
        const float ph0 = 2.0f * kPiF * static_cast<float>(k) / static_cast<float>(segs);
        const float ph1 = 2.0f * kPiF * static_cast<float>(k + 1) / static_cast<float>(segs);
        const float phm = 0.5f * (ph0 + ph1);
        const V3    n0{std::cos(ph0) * s, std::sin(ph0) * s, s}, n1{std::cos(ph1) * s, std::sin(ph1) * s, s};
        const V3    nm{std::cos(phm) * s, std::sin(phm) * s, s};
        const int   a = b.vert({std::cos(ph0), std::sin(ph0), 0.0f}, n0, n0);
        const int   c = b.vert({std::cos(ph1), std::sin(ph1), 0.0f}, n1, n1);
        const int   t = b.vert({0.0f, 0.0f, 1.0f}, nm, nm);
        b.tri(a, c, t);
    }
    const int centre = b.vert({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f});
    const int rim    = static_cast<int>(b.v.size());
    for (int k = 0; k <= segs; ++k) {
        const float ph = 2.0f * kPiF * static_cast<float>(k) / static_cast<float>(segs);
        b.vert({std::cos(ph), std::sin(ph), 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f});
    }
    for (int k = 0; k < segs; ++k) b.tri(centre, rim + k + 1, rim + k);
}

struct LineVertex {
    float pos[4];   // clip space
    float col[4];   // sRGB, alpha
    float edge[2];  // signed distance from the centre line, half width (pixels)
};

struct FrameConstants {
    float viewProj[16];
    float eyeOrtho[4], rightTanX[4], upTanY[4], backPx[4], viewport[4], key[4], targetDist[4];
    float gridU[4], gridV[4], gridN[4], colorU[4], colorV[4], bgTop[4], bgBottom[4], aoRect[4], aoParams[4];
    float footRect[4], footParams[4];
    float casterA[kMaxCasters][4], casterB[kMaxCasters][4];
};
static_assert(sizeof(FrameConstants) % 16 == 0, "constant buffers are made of 16-byte registers");

struct ObjectConstants {
    float world[16], rot[16], albedo[4], material[4], extra[4], paint[4], paintColor[4];
};
static_assert(sizeof(ObjectConstants) % 16 == 0, "constant buffers are made of 16-byte registers");
constexpr int kMaxInstances = 64;  // the shaders' objects[]

using CompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT,
                                   UINT, ID3DBlob**, ID3DBlob**);

// D3DCompile from the system's d3dcompiler_47.dll (only from System32, never from the program's folder).
inline CompileFn shaderCompiler() {
    static const CompileFn fn = [] {
        HMODULE m = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return m ? reinterpret_cast<CompileFn>(reinterpret_cast<void*>(GetProcAddress(m, "D3DCompile"))) : nullptr;
    }();
    return fn;
}

}  // namespace detail

// ---- Renderer ----------------------------------------------------------------------------------------
class Renderer {
public:
    Renderer() = default;
    ~Renderer() { release(); }
    Renderer(const Renderer&)            = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Compiles the shaders and creates the meshes and states. On failure `error` says why.
    bool init(ID3D11Device* device, ID3D11DeviceContext* context, std::string& error);
    void release();
    bool ready() const { return device_ != nullptr; }
    int  samples() const { return samples_; }

    // Starts a frame of cam.width x cam.height pixels and draws the background.
    bool begin(const Camera& cam, const FrameInputs& in);
    void mesh(Mesh m, const Placement& at, const Material& mat);
    // Many objects of one shape at once (kMaxInstances to a draw call), without rims.
    void meshes(Mesh m, const std::vector<std::pair<Placement, Material>>& objects);
    // The dark rim around an object (or the orange one of a selected object), widthPx wide.
    void outline(Mesh m, const Placement& at, Rgba color, float widthPx);
    // A see-through copy of an object (ghosts, motion blur), queued until flushGhosts, which draws
    // the copies after everything else: they blend over what is behind them. They write depth, so
    // where copies overlap the front one shows, once; spheres are drawn first, then the rest, each
    // kind in the order queued (all copies of one mesh in one instanced draw).
    void ghost(Mesh m, const Placement& at, const Material& mat, float opacity);
    void flushGhosts();
    // The grid and the shadows on the floor; after the opaque meshes, which hide it.
    void grid();
    // Lines in world space, drawn as smooth strips of the given width; queued until flushLines.
    void polyline(const LinePoint* pts, size_t n, bool closed);
    void polyline(const V3* pts, size_t n, Rgba color, float width, bool closed);
    void flushLines(bool depthTest);
    // Resolves the frame and copies it into dst with its top-left corner at (x, y).
    void finish(ID3D11Texture2D* dst, int x, int y);

private:
    struct ScreenPoint {
        float x, y, z, w;  // viewport pixels, and clip-space z and w
        Rgba  c;
        float half;
    };
    struct Range {
        UINT start = 0, count = 0;
        INT  base = 0;
    };

    bool compile(const char* entry, const char* profile, ID3DBlob** code, std::string& error);
    bool createTargets(int w, int h);
    void releaseTargets();
    void upload(ID3D11Buffer* buffer, const void* data, size_t size);
    void drawMesh(Mesh m, ID3D11PixelShader* ps, ID3D11RasterizerState* rs, ID3D11BlendState* bs = nullptr, UINT instances = 1);
    static detail::ObjectConstants objectConstants(const Placement& at, const Material& mat, float opacity);
    std::vector<detail::ObjectConstants> ghosts_[kMeshCount];
    void fullScreen(ID3D11PixelShader* ps, ID3D11BlendState* bs, ID3D11DepthStencilState* ds);
    void emitStrip();

    ID3D11Device*            device_       = nullptr;
    ID3D11DeviceContext*     ctx_          = nullptr;
    ID3D11VertexShader*      vsMesh_       = nullptr;
    ID3D11VertexShader*      vsFull_       = nullptr;
    ID3D11VertexShader*      vsLine_       = nullptr;
    ID3D11PixelShader*       psMesh_       = nullptr;
    ID3D11PixelShader*       psFlat_       = nullptr;
    ID3D11PixelShader*       psBackground_ = nullptr;
    ID3D11PixelShader*       psGrid_       = nullptr;
    ID3D11PixelShader*       psLine_       = nullptr;
    ID3D11InputLayout*       meshLayout_   = nullptr;
    ID3D11InputLayout*       lineLayout_   = nullptr;
    ID3D11Buffer*            meshVB_       = nullptr;
    ID3D11Buffer*            meshIB_       = nullptr;
    ID3D11Buffer*            lineVB_       = nullptr;
    ID3D11Buffer*            frameCB_      = nullptr;
    ID3D11Buffer*            objectCB_     = nullptr;
    ID3D11RasterizerState*   rsSolid_      = nullptr;
    ID3D11RasterizerState*   rsHull_       = nullptr;
    ID3D11RasterizerState*   rsNone_       = nullptr;
    ID3D11DepthStencilState* dsWrite_      = nullptr;
    ID3D11DepthStencilState* dsTest_       = nullptr;
    ID3D11DepthStencilState* dsOff_        = nullptr;
    ID3D11BlendState*        bsOpaque_     = nullptr;
    ID3D11BlendState*        bsAlpha_      = nullptr;
    ID3D11BlendState*        bsPremul_     = nullptr;
    ID3D11Texture2D*         color_        = nullptr;
    ID3D11Texture2D*         depth_        = nullptr;
    ID3D11Texture2D*         resolved_     = nullptr;
    ID3D11RenderTargetView*  rtv_          = nullptr;
    ID3D11DepthStencilView*  dsv_          = nullptr;
    size_t                   lineCapacity_ = 0;  // vertices
    int                      width_ = 0, height_ = 0, samples_ = 1;
    Range                    meshes_[kMeshCount];
    Camera                   cam_;
    std::vector<detail::LineVertex> lines_;
    std::vector<ScreenPoint>        run_, strip_;
    std::vector<LinePoint>          points_;
};

inline bool Renderer::compile(const char* entry, const char* profile, ID3DBlob** code, std::string& error) {
    const detail::CompileFn fn = detail::shaderCompiler();
    if (!fn) {
        error = "d3dcompiler_47.dll could not be loaded";
        return false;
    }
    ID3DBlob*     messages = nullptr;
    const HRESULT hr = fn(kShaderSource, sizeof(kShaderSource) - 1, "viewport3d.hpp", nullptr, nullptr, entry, profile,
                          D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code, &messages);
    if (FAILED(hr)) {
        error = std::string("shader ") + entry + ": ";
        error += messages ? std::string(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize())
                          : std::string("compilation failed");
    }
    detail::release(messages);
    return SUCCEEDED(hr);
}

inline bool Renderer::init(ID3D11Device* device, ID3D11DeviceContext* context, std::string& error) {
    release();
    device_ = device;
    device_->AddRef();
    ctx_ = context;
    ctx_->AddRef();

    // Shaders (model 4.0, which every Direct3D 11 device runs, down to feature level 10.0).
    struct VS {
        const char*          entry;
        ID3D11VertexShader** shader;
    };
    struct PS {
        const char*         entry;
        ID3D11PixelShader** shader;
    };
    const VS vss[] = {{"vsMesh", &vsMesh_}, {"vsFull", &vsFull_}, {"vsLine", &vsLine_}};
    const PS pss[] = {{"psMesh", &psMesh_}, {"psFlat", &psFlat_}, {"psBackground", &psBackground_}, {"psGrid", &psGrid_},
                      {"psLine", &psLine_}};
    bool ok = true;
    for (const VS& s : vss) {
        ID3DBlob* code = nullptr;
        ok = ok && compile(s.entry, "vs_4_0", &code, error);
        ok = ok && SUCCEEDED(device_->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, s.shader));
        if (ok && s.shader == &vsMesh_) {
            const D3D11_INPUT_ELEMENT_DESC layout[] = {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
            };
            ok = SUCCEEDED(device_->CreateInputLayout(layout, 3, code->GetBufferPointer(), code->GetBufferSize(), &meshLayout_));
        }
        if (ok && s.shader == &vsLine_) {
            const D3D11_INPUT_ELEMENT_DESC layout[] = {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
            };
            ok = SUCCEEDED(device_->CreateInputLayout(layout, 3, code->GetBufferPointer(), code->GetBufferSize(), &lineLayout_));
        }
        detail::release(code);
    }
    for (const PS& s : pss) {
        ID3DBlob* code = nullptr;
        ok = ok && compile(s.entry, "ps_4_0", &code, error);
        ok = ok && SUCCEEDED(device_->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, s.shader));
        detail::release(code);
    }
    if (!ok) {
        if (error.empty()) error = "the shaders could not be created";
        release();
        return false;
    }

    // Meshes, all in one vertex and one index buffer.
    detail::MeshBuilder all;
    auto add = [&](Mesh id, detail::MeshBuilder&& m) {
        meshes_[id] = {static_cast<UINT>(all.i.size()), static_cast<UINT>(m.i.size()), static_cast<INT>(all.v.size())};
        all.v.insert(all.v.end(), m.v.begin(), m.v.end());
        all.i.insert(all.i.end(), m.i.begin(), m.i.end());
    };
    detail::MeshBuilder m;
    detail::buildSphere(m, 48, 24);
    add(kSphere, std::move(m));
    m = {};
    detail::buildTube(m, 40, false);
    add(kTube, std::move(m));
    m = {};
    detail::buildCylinder(m, 40);
    add(kCylinder, std::move(m));
    m = {};
    detail::buildBox(m);
    add(kBox, std::move(m));
    m = {};
    detail::buildCone(m, 32);
    add(kCone, std::move(m));

    D3D11_BUFFER_DESC      bd{};
    D3D11_SUBRESOURCE_DATA init{};
    bd.Usage     = D3D11_USAGE_IMMUTABLE;
    bd.ByteWidth = static_cast<UINT>(all.v.size() * sizeof(detail::MeshVertex));
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    init.pSysMem = all.v.data();
    ok = SUCCEEDED(device_->CreateBuffer(&bd, &init, &meshVB_));
    bd.ByteWidth = static_cast<UINT>(all.i.size() * sizeof(uint16_t));
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    init.pSysMem = all.i.data();
    ok = ok && SUCCEEDED(device_->CreateBuffer(&bd, &init, &meshIB_));
    bd.Usage          = D3D11_USAGE_DYNAMIC;
    bd.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.ByteWidth      = sizeof(detail::FrameConstants);
    ok = ok && SUCCEEDED(device_->CreateBuffer(&bd, nullptr, &frameCB_));
    bd.ByteWidth = sizeof(detail::ObjectConstants) * detail::kMaxInstances;
    ok = ok && SUCCEEDED(device_->CreateBuffer(&bd, nullptr, &objectCB_));

    // Fixed-function states.
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode              = D3D11_FILL_SOLID;
    rd.CullMode              = D3D11_CULL_BACK;
    rd.FrontCounterClockwise = TRUE;  // the meshes wind counter-clockwise seen from outside (right-handed)
    rd.DepthClipEnable       = TRUE;
    rd.MultisampleEnable = TRUE;
    ok = ok && SUCCEEDED(device_->CreateRasterizerState(&rd, &rsSolid_));
    rd.CullMode = D3D11_CULL_FRONT;
    ok = ok && SUCCEEDED(device_->CreateRasterizerState(&rd, &rsHull_));
    rd.CullMode = D3D11_CULL_NONE;
    ok = ok && SUCCEEDED(device_->CreateRasterizerState(&rd, &rsNone_));

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable    = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    ok = ok && SUCCEEDED(device_->CreateDepthStencilState(&dd, &dsWrite_));
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ok = ok && SUCCEEDED(device_->CreateDepthStencilState(&dd, &dsTest_));
    dd.DepthEnable = FALSE;
    ok = ok && SUCCEEDED(device_->CreateDepthStencilState(&dd, &dsOff_));

    D3D11_BLEND_DESC bl{};
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ok = ok && SUCCEEDED(device_->CreateBlendState(&bl, &bsOpaque_));
    bl.RenderTarget[0].BlendEnable    = TRUE;
    bl.RenderTarget[0].SrcBlend       = D3D11_BLEND_SRC_ALPHA;
    bl.RenderTarget[0].DestBlend      = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOp        = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
    ok = ok && SUCCEEDED(device_->CreateBlendState(&bl, &bsAlpha_));
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    ok = ok && SUCCEEDED(device_->CreateBlendState(&bl, &bsPremul_));

    // 4x multisampling where the device has it (every feature level 10.1+ device does).
    samples_ = 1;
    UINT q1 = 0, q2 = 0;
    if (SUCCEEDED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_B8G8R8A8_UNORM, 4, &q1)) && q1 > 0 &&
        SUCCEEDED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_D32_FLOAT, 4, &q2)) && q2 > 0)
        samples_ = 4;

    if (!ok) {
        error = "the 3D resources could not be created";
        release();
    }
    return ok;
}

inline void Renderer::releaseTargets() {
    detail::release(rtv_);
    detail::release(dsv_);
    detail::release(color_);
    detail::release(depth_);
    detail::release(resolved_);
    width_ = height_ = 0;
}

inline void Renderer::release() {
    releaseTargets();
    detail::release(vsMesh_);
    detail::release(vsFull_);
    detail::release(vsLine_);
    detail::release(psMesh_);
    detail::release(psFlat_);
    detail::release(psBackground_);
    detail::release(psGrid_);
    detail::release(psLine_);
    detail::release(meshLayout_);
    detail::release(lineLayout_);
    detail::release(meshVB_);
    detail::release(meshIB_);
    detail::release(lineVB_);
    detail::release(frameCB_);
    detail::release(objectCB_);
    detail::release(rsSolid_);
    detail::release(rsHull_);
    detail::release(rsNone_);
    detail::release(dsWrite_);
    detail::release(dsTest_);
    detail::release(dsOff_);
    detail::release(bsOpaque_);
    detail::release(bsAlpha_);
    detail::release(bsPremul_);
    lineCapacity_ = 0;
    detail::release(ctx_);
    detail::release(device_);
}

inline bool Renderer::createTargets(int w, int h) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width            = static_cast<UINT>(w);
    td.Height           = static_cast<UINT>(h);
    td.MipLevels        = 1;
    td.ArraySize        = 1;
    td.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = static_cast<UINT>(samples_);
    td.Usage            = D3D11_USAGE_DEFAULT;
    td.BindFlags        = D3D11_BIND_RENDER_TARGET;
    bool ok = SUCCEEDED(device_->CreateTexture2D(&td, nullptr, &color_)) &&
              SUCCEEDED(device_->CreateRenderTargetView(color_, nullptr, &rtv_));
    td.Format    = DXGI_FORMAT_D32_FLOAT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ok = ok && SUCCEEDED(device_->CreateTexture2D(&td, nullptr, &depth_)) &&
         SUCCEEDED(device_->CreateDepthStencilView(depth_, nullptr, &dsv_));
    if (samples_ > 1) {  // the multisampled picture is resolved into this one, then copied to the window
        td.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
        ok = ok && SUCCEEDED(device_->CreateTexture2D(&td, nullptr, &resolved_));
    }
    if (!ok) {
        releaseTargets();
        return false;
    }
    width_  = w;
    height_ = h;
    return true;
}

inline void Renderer::upload(ID3D11Buffer* buffer, const void* data, size_t size) {
    D3D11_MAPPED_SUBRESOURCE map{};
    if (SUCCEEDED(ctx_->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) {
        std::memcpy(map.pData, data, size);
        ctx_->Unmap(buffer, 0);
    }
}

inline bool Renderer::begin(const Camera& cam, const FrameInputs& in) {
    if (!device_) return false;
    cam_ = cam;
    if (!rtv_ || cam.width != width_ || cam.height != height_) {
        releaseTargets();
        if (!createTargets(cam.width, cam.height)) return false;
    }

    detail::FrameConstants f{};
    std::memcpy(f.viewProj, cam.viewProj.m, sizeof(f.viewProj));
    detail::set4(f.eyeOrtho, cam.eye, cam.ortho ? 1.0f : 0.0f);
    detail::set4(f.rightTanX, cam.right, cam.tanX);
    detail::set4(f.upTanY, cam.up, cam.tanY);
    detail::set4(f.backPx, cam.back, cam.pixelSize(1.0f));
    f.viewport[2] = static_cast<float>(width_);
    f.viewport[3] = static_cast<float>(height_);
    detail::set4(f.key, normalize(in.keyDir), in.keyIntensity);
    detail::set4(f.targetDist, cam.target, cam.dist);
    detail::set4(f.gridU, in.grid.u, in.grid.background ? 1.0f : 0.0f);
    detail::set4(f.gridV, in.grid.v, 0.0f);
    detail::set4(f.gridN, normalize(cross(in.grid.u, in.grid.v)), in.shadowStrength);
    detail::set4(f.colorU, {in.grid.uColor.r, in.grid.uColor.g, in.grid.uColor.b}, in.grid.uColor.a);
    detail::set4(f.colorV, {in.grid.vColor.r, in.grid.vColor.g, in.grid.vColor.b}, in.grid.vColor.a);
    detail::set4(f.bgTop, in.bgTop, 1.0f);
    detail::set4(f.bgBottom, in.bgBottom, 1.0f);
    std::memcpy(f.aoRect, in.aoRect, sizeof(f.aoRect));
    const int casters = std::clamp(in.casterCount, 0, kMaxCasters);
    f.aoParams[0] = std::max(in.aoReach, 1e-4f);
    f.aoParams[1] = in.aoStrength;
    f.aoParams[2] = static_cast<float>(casters);
    f.aoParams[3] = std::max(in.edgeReach, 1e-4f);
    std::memcpy(f.footRect, in.footRect, sizeof(f.footRect));
    f.footParams[0] = in.footZ;
    f.footParams[1] = std::max(in.footReach, 1e-4f);
    f.footParams[2] = in.footStrength;
    f.footParams[3] = in.edgeStrength;
    for (int i = 0; i < casters; ++i) {
        detail::set4(f.casterA[i], in.casters[i].a, in.casters[i].r);
        detail::set4(f.casterB[i], in.casters[i].b, 0.0f);
    }
    upload(frameCB_, &f, sizeof(f));

    ctx_->OMSetRenderTargets(1, &rtv_, dsv_);
    D3D11_VIEWPORT vp{};
    vp.Width    = static_cast<float>(width_);
    vp.Height   = static_cast<float>(height_);
    vp.MaxDepth = 1.0f;
    ctx_->RSSetViewports(1, &vp);
    const float clear[4] = {in.bgBottom.x, in.bgBottom.y, in.bgBottom.z, 1.0f};
    ctx_->ClearRenderTargetView(rtv_, clear);
    ctx_->ClearDepthStencilView(dsv_, D3D11_CLEAR_DEPTH, 1.0f, 0);
    ID3D11Buffer* cbs[2] = {frameCB_, objectCB_};
    ctx_->VSSetConstantBuffers(0, 2, cbs);
    ctx_->PSSetConstantBuffers(0, 2, cbs);
    fullScreen(psBackground_, bsOpaque_, dsOff_);
    return true;
}

inline void Renderer::drawMesh(Mesh m, ID3D11PixelShader* ps, ID3D11RasterizerState* rs, ID3D11BlendState* bs, UINT instances) {
    const UINT stride = sizeof(detail::MeshVertex), offset = 0;
    ctx_->IASetInputLayout(meshLayout_);
    ctx_->IASetVertexBuffers(0, 1, &meshVB_, &stride, &offset);
    ctx_->IASetIndexBuffer(meshIB_, DXGI_FORMAT_R16_UINT, 0);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vsMesh_, nullptr, 0);
    ctx_->PSSetShader(ps, nullptr, 0);
    ctx_->RSSetState(rs);
    ctx_->OMSetDepthStencilState(dsWrite_, 0);
    const float factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ctx_->OMSetBlendState(bs ? bs : bsOpaque_, factor, 0xFFFFFFFFu);
    if (instances == 1) ctx_->DrawIndexed(meshes_[m].count, meshes_[m].start, meshes_[m].base);
    else ctx_->DrawIndexedInstanced(meshes_[m].count, instances, meshes_[m].start, meshes_[m].base, 0);
}

inline void Renderer::mesh(Mesh m, const Placement& at, const Material& mat) {
    const detail::ObjectConstants o = objectConstants(at, mat, 1.0f);
    upload(objectCB_, &o, sizeof(o));
    drawMesh(m, psMesh_, rsSolid_);
}

inline void Renderer::meshes(Mesh m, const std::vector<std::pair<Placement, Material>>& objects) {
    std::vector<detail::ObjectConstants> list;
    list.reserve(objects.size());
    for (const std::pair<Placement, Material>& o : objects) list.push_back(objectConstants(o.first, o.second, 1.0f));
    for (size_t at = 0; at < list.size(); at += detail::kMaxInstances) {
        const size_t n = std::min(list.size() - at, static_cast<size_t>(detail::kMaxInstances));
        upload(objectCB_, &list[at], n * sizeof(detail::ObjectConstants));
        drawMesh(m, psMesh_, rsSolid_, nullptr, static_cast<UINT>(n));
    }
}

inline void Renderer::ghost(Mesh m, const Placement& at, const Material& mat, float opacity) {
    if (opacity > 0.0f) ghosts_[m].push_back(objectConstants(at, mat, std::min(opacity, 1.0f)));
}

inline void Renderer::flushGhosts() {
    static_assert(kSphere == 0, "spheres first: the ends of rods inside balls then stay hidden");
    for (int k = 0; k < kMeshCount; ++k) {
        const Mesh                            m    = static_cast<Mesh>(k);
        std::vector<detail::ObjectConstants>& list = ghosts_[m];
        for (size_t at = 0; at < list.size(); at += detail::kMaxInstances) {
            const size_t n = std::min(list.size() - at, static_cast<size_t>(detail::kMaxInstances));
            upload(objectCB_, &list[at], n * sizeof(detail::ObjectConstants));
            drawMesh(m, psMesh_, rsSolid_, bsAlpha_, static_cast<UINT>(n));
        }
        list.clear();
    }
}

inline detail::ObjectConstants Renderer::objectConstants(const Placement& at, const Material& mat, float opacity) {
    detail::ObjectConstants o{};
    std::memcpy(o.world, at.world.m, sizeof(o.world));
    std::memcpy(o.rot, at.rot.m, sizeof(o.rot));
    detail::set4(o.albedo, mat.color, opacity);
    o.material[0] = mat.metallic;
    o.material[1] = std::clamp(mat.roughness, 0.02f, 1.0f);
    o.material[2] = mat.unlit;
    o.extra[0]    = static_cast<float>(mat.selfMask);
    o.extra[1]    = 0.5f * (mat.paintFrom + mat.paintTo);
    detail::set4(o.paint, mat.paintAxis, std::max(0.0f, 0.5f * (mat.paintTo - mat.paintFrom)));
    detail::set4(o.paintColor, mat.paintColor, std::clamp(mat.paintRoughness, 0.02f, 1.0f));
    return o;
}

inline void Renderer::outline(Mesh m, const Placement& at, Rgba color, float widthPx) {
    detail::ObjectConstants o{};
    std::memcpy(o.world, at.world.m, sizeof(o.world));
    std::memcpy(o.rot, at.rot.m, sizeof(o.rot));
    detail::set4(o.albedo, {color.r, color.g, color.b}, color.a);
    o.material[2] = 1.0f;
    o.material[3] = widthPx;
    upload(objectCB_, &o, sizeof(o));
    drawMesh(m, psFlat_, rsHull_);
}

inline void Renderer::fullScreen(ID3D11PixelShader* ps, ID3D11BlendState* bs, ID3D11DepthStencilState* ds) {
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vsFull_, nullptr, 0);
    ctx_->PSSetShader(ps, nullptr, 0);
    ctx_->RSSetState(rsNone_);
    ctx_->OMSetDepthStencilState(ds, 0);
    const float factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ctx_->OMSetBlendState(bs, factor, 0xFFFFFFFFu);
    ctx_->Draw(3, 0);
}

inline void Renderer::grid() { fullScreen(psGrid_, bsPremul_, dsTest_); }

inline void Renderer::polyline(const V3* pts, size_t n, Rgba color, float width, bool closed) {
    points_.clear();
    for (size_t i = 0; i < n; ++i) points_.push_back({pts[i], color, width});
    polyline(points_.data(), n, closed);
}

// Projects the points and splits the line where it passes behind the near plane; each visible
// piece becomes a strip in emitStrip.
inline void Renderer::polyline(const LinePoint* pts, size_t n, bool closed) {
    if (n < 2) return;
    const float W = static_cast<float>(cam_.width), H = static_cast<float>(cam_.height);
    auto screen = [&](const V4& c, Rgba col, float width) {
        return ScreenPoint{(c.x / c.w * 0.5f + 0.5f) * W, (0.5f - c.y / c.w * 0.5f) * H, c.z, c.w, col, 0.5f * width};
    };
    auto mixed = [](Rgba a, Rgba b, float t) {
        return Rgba{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
    };
    run_.clear();
    const size_t count = closed ? n + 1 : n;
    V4   prev{};
    bool prevIn = false;
    for (size_t i = 0; i < count; ++i) {
        const LinePoint& q  = pts[i % n];
        const V4         c  = cam_.viewProj * V4{q.p.x, q.p.y, q.p.z, 1.0f};
        const bool       in = c.z >= 0.0f;
        if (i > 0 && in != prevIn) {  // the segment crosses the near plane (clip z = 0): cut it there
            const LinePoint& qp = pts[(i - 1) % n];
            const float      t  = prev.z / (prev.z - c.z);
            const V4 x{prev.x + (c.x - prev.x) * t, prev.y + (c.y - prev.y) * t, 0.0f, prev.w + (c.w - prev.w) * t};
            run_.push_back(screen(x, mixed(qp.color, q.color, t), qp.width + (q.width - qp.width) * t));
            if (!in) {
                emitStrip();
                run_.clear();
            }
        }
        if (in) run_.push_back(screen(c, q.color, q.width));
        prev   = c;
        prevIn = in;
    }
    emitStrip();
}

// Turns a projected polyline into triangles: a strip with mitred joints, one pixel wider on each
// side than the line, for the fading edge.
inline void Renderer::emitStrip() {
    strip_.clear();
    for (const ScreenPoint& s : run_)  // points on top of each other have no direction
        if (strip_.empty() || std::hypot(s.x - strip_.back().x, s.y - strip_.back().y) > 0.05f) strip_.push_back(s);
    const size_t n = strip_.size();
    if (n < 2) return;
    const float W = static_cast<float>(cam_.width), H = static_cast<float>(cam_.height);
    auto normalAt = [&](size_t i, float& nx, float& ny) {  // unit normal, lengthened at a joint to keep the width
        auto dir = [&](size_t a, size_t b, float& dx, float& dy) {
            dx = strip_[b].x - strip_[a].x;
            dy = strip_[b].y - strip_[a].y;
            const float l = std::hypot(dx, dy);
            dx /= l;
            dy /= l;
        };
        float dx, dy;
        if (i == 0 || i == n - 1) {
            if (i == 0) dir(0, 1, dx, dy);
            else dir(n - 2, n - 1, dx, dy);
            nx = -dy;
            ny = dx;
            return;
        }
        float ax, ay, bx, by;
        dir(i - 1, i, ax, ay);
        dir(i, i + 1, bx, by);
        float mx = -ay - by, my = ax + bx;
        const float ml = std::hypot(mx, my);
        if (ml < 1e-3f) {  // the line doubles back on itself
            nx = -by;
            ny = bx;
            return;
        }
        mx /= ml;
        my /= ml;
        const float k = 1.0f / std::max(mx * -by + my * bx, 0.4f);
        nx = mx * k;
        ny = my * k;
    };
    auto vertex = [&](const ScreenPoint& s, float nx, float ny, float side) {
        const float e  = s.half + 1.0f;
        const float sx = s.x + nx * e * side, sy = s.y + ny * e * side;
        detail::LineVertex v{};
        v.pos[0]  = (sx / W * 2.0f - 1.0f) * s.w;
        v.pos[1]  = (1.0f - sy / H * 2.0f) * s.w;
        v.pos[2]  = s.z;
        v.pos[3]  = s.w;
        v.col[0]  = s.c.r;
        v.col[1]  = s.c.g;
        v.col[2]  = s.c.b;
        v.col[3]  = s.c.a;
        v.edge[0] = e * side;
        v.edge[1] = s.half;
        return v;
    };
    float px, py;
    normalAt(0, px, py);
    for (size_t i = 0; i + 1 < n; ++i) {
        float qx, qy;
        normalAt(i + 1, qx, qy);
        const detail::LineVertex l0 = vertex(strip_[i], px, py, 1.0f), r0 = vertex(strip_[i], px, py, -1.0f);
        const detail::LineVertex l1 = vertex(strip_[i + 1], qx, qy, 1.0f), r1 = vertex(strip_[i + 1], qx, qy, -1.0f);
        lines_.insert(lines_.end(), {l0, r0, l1, r0, r1, l1});
        px = qx;
        py = qy;
    }
}

inline void Renderer::flushLines(bool depthTest) {
    if (lines_.empty() || !device_) {
        lines_.clear();
        return;
    }
    if (lines_.size() > lineCapacity_) {
        detail::release(lineVB_);
        lineCapacity_ = std::max<size_t>(4096, lines_.size() * 2);
        D3D11_BUFFER_DESC bd{};
        bd.Usage          = D3D11_USAGE_DYNAMIC;
        bd.ByteWidth      = static_cast<UINT>(lineCapacity_ * sizeof(detail::LineVertex));
        bd.BindFlags      = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device_->CreateBuffer(&bd, nullptr, &lineVB_))) {
            lineCapacity_ = 0;
            lines_.clear();
            return;
        }
    }
    upload(lineVB_, lines_.data(), lines_.size() * sizeof(detail::LineVertex));
    const UINT stride = sizeof(detail::LineVertex), offset = 0;
    ctx_->IASetInputLayout(lineLayout_);
    ctx_->IASetVertexBuffers(0, 1, &lineVB_, &stride, &offset);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vsLine_, nullptr, 0);
    ctx_->PSSetShader(psLine_, nullptr, 0);
    ctx_->RSSetState(rsNone_);
    ctx_->OMSetDepthStencilState(depthTest ? dsTest_ : dsOff_, 0);
    const float factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ctx_->OMSetBlendState(bsAlpha_, factor, 0xFFFFFFFFu);
    ctx_->Draw(static_cast<UINT>(lines_.size()), 0);
    lines_.clear();
}

inline void Renderer::finish(ID3D11Texture2D* dst, int x, int y) {
    if (!rtv_ || !dst || x < 0 || y < 0) return;
    ID3D11Texture2D* src = color_;
    if (samples_ > 1) {
        ctx_->ResolveSubresource(resolved_, 0, color_, 0, DXGI_FORMAT_B8G8R8A8_UNORM);
        src = resolved_;
    }
    D3D11_TEXTURE2D_DESC d{};
    dst->GetDesc(&d);
    const int w = std::min(width_, static_cast<int>(d.Width) - x), h = std::min(height_, static_cast<int>(d.Height) - y);
    if (w > 0 && h > 0) {
        D3D11_BOX box{0, 0, 0, static_cast<UINT>(w), static_cast<UINT>(h), 1};
        ctx_->CopySubresourceRegion(dst, 0, static_cast<UINT>(x), static_cast<UINT>(y), 0, src, 0, &box);
    }
    ctx_->OMSetRenderTargets(0, nullptr, nullptr);  // Direct2D draws next, into the window's own buffer
}

}  // namespace v3d
