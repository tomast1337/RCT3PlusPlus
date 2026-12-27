// SPDX-License-Identifier: GPL-3.0-or-later
//
// render::Shader::LitCrossing and LitCrossingCutout: the Lit fragment stage (lit.slang) behind a vertex stage
// for an object drawn at two levels of detail while the eye's distance runs through its band. Positions and
// normals are in world space.
import common;

// The start of lit.slang's push block: the fraction of sky.w moves the texture along v.
struct CrossingDraw
{
    float4x4 transform;
    float4 sun_direction;
    float4 sun;
    float4 sky;
}
[[vk::push_constant]] ConstantBuffer<CrossingDraw> u_draw;
// lit.slang's u_sun_view, for the wind in its third row.
[[vk::binding(0, 3)]] Texture2D u_sun_view;

struct Corner
{
    [[vk::location(0)]] float3 position;
    [[vk::location(1)]] float4 color;
    [[vk::location(2)]] float2 uv;
    [[vk::location(3)]] float3 normal;
    [[vk::location(4)]] float4 band; ///< The object's anchor, and the distance its crossing starts at
    /// The distance it ends at, and 1 on the coarser level, -1 on the finer; 2 and -2 tint them to show them.
    [[vk::location(5)]] float2 side;
    [[vk::location(6)]] float2 sway; ///< How far it sways in the wind, and its phase (park::GroundVertex::sway)
}

[shader("vertex")]
LitVaryings vertex_main(Corner c)
{
    const float3 world = (uint(u_draw.sky.w) & kSwayFlag) != 0u ? swayed(c.position, c.sway, u_sun_view.Load(int3(0, 2, 0))) : c.position;
    LitVaryings result = { mul(u_draw.transform, float4(world, 1.0)), c.color, c.uv + float2(0.0, frac(u_draw.sky.w)), c.normal, world, float2(0.0), eye_of(u_draw.transform) };
    // A view without perspective draws both levels whole; side 0 draws the object whole.
    if (result.eye.w < 0.5)
        return result;
    const float through = clamp((distance(result.eye.xyz, c.band.xyz) - c.band.w) / max(c.side.x - c.band.w, 1e-3), 0.0, 1.0);
    result.cross = float2(through, c.side.y);
    return result;
}
