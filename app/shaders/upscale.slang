// SPDX-License-Identifier: GPL-3.0-or-later
//
// render::Shader::Upscale, the park's 3D view drawn at fewer pixels brought up to the screen's (the Upscaling
// option), drawn with the Textured vertex stage. With `color.a` at 1 it grows `u_texture` to the size drawn:
// each pixel weighs the sixteen texels round it with a kernel stretched along the edge it sits on and narrowed
// across it, so edges come out smooth along their length and sharp across, then is held between the four
// nearest texels so the kernel's negative lobe does not ring. With `color.a` at 0 it sharpens `u_texture` at its
// own size by `color.r` (0 to 1): each pixel is pushed away from the average of its four neighbours, less where
// the neighbourhood is already near black or white, and held within that neighbourhood.
import common;

[[vk::binding(0, 0)]] Texture2D u_texture;
[[vk::binding(0, 1)]] SamplerState u_sampler;

float3 texel(int2 at)
{
    return u_texture.Load(int3(clamp(at, int2(0), texels_of(u_texture) - 1), 0)).rgb;
}

float luma(float3 c)
{
    return dot(c, float3(0.299, 0.587, 0.114));
}

float3 grow(float2 uv)
{
    const float2 p = uv * size_of(u_texture) - 0.5;
    const int2 base = int2(floor(p));
    const float2 f = p - floor(p);
    float3 taps[4][4];
    float lumas[4][4];
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
        {
            taps[y][x] = texel(base + int2(x - 1, y - 1));
            lumas[y][x] = luma(taps[y][x]);
        }
    // Which way the edge at the point runs: the brightness's slopes at the four nearest texels, blended by where the
    // point sits between them, summed as squares so the two opposite sides of a thin line add up rather than cancel.
    float3 tensor = float3(0.0); // xx, yy, xy
    for (int y = 1; y < 3; ++y)
        for (int x = 1; x < 3; ++x)
        {
            const float share = (x == 1 ? 1.0 - f.x : f.x) * (y == 1 ? 1.0 - f.y : f.y);
            const float2 g = float2(lumas[y][x + 1] - lumas[y][x - 1], lumas[y + 1][x] - lumas[y - 1][x]);
            tensor += share * float3(g.x * g.x, g.y * g.y, g.x * g.y);
        }
    const float spread = sqrt((tensor.x - tensor.y) * (tensor.x - tensor.y) + 4.0 * tensor.z * tensor.z);
    const float angle = 0.5 * atan2(2.0 * tensor.z, tensor.x - tensor.y);
    const float2 across = float2(cos(angle), sin(angle));
    const float2 along = float2(-across.y, across.x);
    // How strongly one way: the steeper slope's size (a step of a quarter of full brightness counts in full; chosen
    // by eye), times how much steeper it is than the slope the other way.
    const float steep = sqrt(0.5 * (tensor.x + tensor.y + spread));
    const float edge = saturate(steep * 4.0) * spread / max(tensor.x + tensor.y, 1e-6);
    float3 sum = float3(0.0);
    float weights = 0.0;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
        {
            const float2 d = float2(x - 1, y - 1) - f;
            const float a = dot(d, along) / (1.0 + edge);
            const float c = dot(d, across) * (1.0 + 0.5 * edge);
            const float r2 = min(a * a + c * c, 4.0);
            // Shaped like a two-lobe windowed sinc: 1 at the texel, 0 at a distance of 1 and of 2, a small negative
            // lobe between them that keeps edges crisp.
            const float window = 1.0 - 0.25 * r2;
            const float w = window * window * (1.0 - r2) * (r2 < 1.0 ? 1.0 : 0.25);
            sum += taps[y][x] * w;
            weights += w;
        }
    const float3 low = min(min(taps[1][1], taps[1][2]), min(taps[2][1], taps[2][2]));
    const float3 high = max(max(taps[1][1], taps[1][2]), max(taps[2][1], taps[2][2]));
    return clamp(sum / max(weights, 1e-4), low, high);
}

float3 sharpen(int2 at, float amount)
{
    const float3 c = texel(at);
    const float3 n = texel(at + int2(0, -1));
    const float3 s = texel(at + int2(0, 1));
    const float3 e = texel(at + int2(1, 0));
    const float3 w = texel(at + int2(-1, 0));
    const float3 low = min(c, min(min(n, s), min(e, w)));
    const float3 high = max(c, max(max(n, s), max(e, w)));
    // Room to push before reaching black or white, as a share of the brightest: little on hard edges and in the
    // darks and lights, so those are not over-sharpened.
    const float3 room = sqrt(saturate(min(low, 1.0 - high) / max(high, 1e-4)));
    const float3 push = -0.2 * amount * room; // Chosen by eye: the neighbours' weight at full sharpness
    const float3 sharpened = (c + push * (n + s + e + w)) / (1.0 + 4.0 * push);
    return clamp(sharpened, low, high);
}

[shader("fragment")]
float4 fragment_main(TexturedVaryings v) : SV_Target
{
    if (v.color.a > 0.5)
        return float4(grow(v.uv), 1.0);
    return float4(sharpen(int2(v.uv * size_of(u_texture)), v.color.r), 1.0);
}
