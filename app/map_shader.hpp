// app/map_shader.hpp - the map of chaos's compute shader (app/map.cpp).
#pragma once
#include "common.hpp"

namespace dpapp {

// ---- Map of chaos: a compute shader -----------------------------------------------------------------
// One thread per pixel: a pendulum released at rest from the pixel's two angles (theta 1 across, from
// -180 to 180 degrees; theta 2 up), stepped with RK4 in single precision, until an arm first goes over
// the top. The equations are those of dp::rates, with the bearings' friction and the air's drag.
// Each pass steps them on by a few hundred steps, so that the map fills in as the frames go by.
inline constexpr char kMapShader[] = R"hlsl(
cbuffer Map : register(b0)
{
    float4 mass;   // x = M11 (arm 1 about the pivot, with ball 2), y = L1 S2, z = M22, w = time step
    float4 grav;   // x, y = gravity's torque coefficients of arms 1, 2; z = bearing friction; w = time at the pass's start
    float4 drag;   // x, y = balls 1, 2 (1/2 rho Cd pi r^2); z, w = rods 1, 2 (1/2 rho Cd D)
    float4 arms;   // x = L1, y = L2
    uint4  grid;   // x = pixels a side, y = steps this pass, z = 1 to start afresh
};
RWStructuredBuffer<float4> state : register(u0);
RWStructuredBuffer<float>  flip  : register(u1);  // 0 not yet; t: arm 1 went over at t; -t: arm 2; 1e9: blew up

static const float PI = 3.14159265;
static const float xg[8] = {-0.9602899, -0.7966665, -0.5255324, -0.1834346, 0.1834346, 0.5255324, 0.7966665, 0.9602899};
static const float wg[8] = {0.1012285, 0.2223810, 0.3137066, 0.3626838, 0.3626838, 0.3137066, 0.2223810, 0.1012285};

float4 rates(float4 s)
{
    float L1 = arms.x, L2 = arms.y;
    float tj = -grav.z * (s.w - s.z);  // the joint's friction, on arm 2
    float Q1 = -grav.z * s.z - tj, Q2 = tj;
    float c1 = cos(s.x), s1 = sin(s.x), c2 = cos(s.y), s2 = sin(s.y);
    if (drag.x > 0.0) { float v = L1 * s.z; Q1 -= drag.x * abs(v) * v * L1; }
    if (drag.y > 0.0)
    {
        float vx = L1 * s.z * c1 + L2 * s.w * c2, vy = L1 * s.z * s1 + L2 * s.w * s2;
        float sp = sqrt(vx * vx + vy * vy);
        float fx = -drag.y * sp * vx, fy = -drag.y * sp * vy;
        Q1 += (fx * c1 + fy * s1) * L1;
        Q2 += (fx * c2 + fy * s2) * L2;
    }
    if (drag.z > 0.0) Q1 -= drag.z * abs(s.z) * s.z * L1 * L1 * L1 * L1 * 0.25;
    float d = s.x - s.y, sd = sin(d), cd = cos(d);
    if (drag.w > 0.0)
    {
        float u0 = L1 * s.z * cd;
        [unroll] for (int i = 0; i < 8; ++i)
        {
            float x = 0.5 * L2 * (1.0 + xg[i]);
            float u = u0 + x * s.w;
            float f = -drag.w * abs(u) * u * (0.5 * L2 * wg[i]);
            Q1 += f * L1 * cd;
            Q2 += f * x;
        }
    }
    float M12 = mass.y * cd;
    float F1 = -mass.y * sd * s.w * s.w - grav.x * s1 + Q1;
    float F2 =  mass.y * sd * s.z * s.z - grav.y * s2 + Q2;
    float det = mass.x * mass.z - M12 * M12;
    return float4(s.z, s.w, (mass.z * F1 - M12 * F2) / det, (mass.x * F2 - M12 * F1) / det);
}

[numthreads(64, 1, 1)]
void csMap(uint3 id : SV_DispatchThreadID)
{
    uint n = grid.x, i = id.x;
    if (i >= n * n) return;
    if (grid.z != 0u)
    {
        float th1 = ((float(i % n) + 0.5) / float(n) * 2.0 - 1.0) * PI;
        float th2 = (1.0 - (float(i / n) + 0.5) / float(n) * 2.0) * PI;
        state[i] = float4(th1, th2, 0.0, 0.0);
        flip[i] = 0.0;
    }
    if (flip[i] != 0.0) return;
    float4 s = state[i];
    float h = mass.w, t = grav.w, f = 0.0;
    [loop] for (uint k = 0u; k < grid.y; ++k)
    {
        float4 k1 = rates(s);
        float4 k2 = rates(s + k1 * (0.5 * h));
        float4 k3 = rates(s + k2 * (0.5 * h));
        float4 k4 = rates(s + k3 * h);
        s += (k1 + 2.0 * k2 + 2.0 * k3 + k4) * (h / 6.0);
        t += h;
        if (abs(s.x) > PI) { f = t; break; }
        if (abs(s.y) > PI) { f = -t; break; }
        if (!(abs(s.z) < 1e4 && abs(s.w) < 1e4)) { f = 1e9; break; }
    }
    state[i] = s;
    flip[i] = f;
}
)hlsl";

}  // namespace dpapp
