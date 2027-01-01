// SPDX-License-Identifier: GPL-3.0-or-later
//
// Backend-neutral value types of the render API: resource handles, resource descriptions and draw commands.
// Nothing here names a graphics API, so game code that builds these never depends on one.
//
// Conventions shared by every backend:
//  - Clip space is left-handed with Y up and depth 0..1, matching math/glm.hpp.
//  - Front faces wind clockwise as seen on screen.
//  - Colours are linear floats 0..1.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "math/hex_colour.hpp"
#include "math/texture_shift.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::render
{

    struct Extent
    {
        u32 width = 0;
        u32 height = 0;
    };

    struct Color
    {
        f32 r = 0;
        f32 g = 0;
        f32 b = 0;
        f32 a = 1;
    };

    /// The colour `text` ("#rrggbb" or "#rrggbbaa") names, as floats; see math/hex_colour.hpp.
    consteval Color hex(std::string_view text)
    {
        const glm::vec4 c = math::unit<glm::vec4>(math::hex(text));
        return { c.x, c.y, c.z, c.w };
    }

    // Handles are opaque ids owned by the device that created them. Id 0 is never issued, so a
    // value-initialised handle means "none".
    struct BufferHandle
    {
        u32 id = 0;
        explicit operator bool() const
        {
            return id != 0;
        }
        auto operator<=>(const BufferHandle&) const = default;
    };

    struct PipelineHandle
    {
        u32 id = 0;
        explicit operator bool() const
        {
            return id != 0;
        }
        auto operator<=>(const PipelineHandle&) const = default;
    };

    struct TextureHandle
    {
        u32 id = 0;
        explicit operator bool() const
        {
            return id != 0;
        }
        auto operator<=>(const TextureHandle&) const = default;
    };

    enum class BufferUsage : u8
    {
        Vertex,
        Index,
    };

    /// Contents are copied at creation; the buffer is immutable afterwards.
    struct BufferDesc
    {
        BufferUsage usage = BufferUsage::Vertex;
        std::span<const std::byte> data;
        std::string_view label;
    };

    /// A range of a buffer. Per-frame data from `Device::allocate_transient` comes back as one.
    struct BufferSlice
    {
        BufferHandle buffer;
        u32 offset = 0; ///< Bytes from the start of the buffer
    };

    enum class TextureFormat : u8
    {
        Rgba8,       ///< 4 bytes per pixel, R first, unsigned normalised
        Rgba32Float, ///< 16 bytes per pixel, R first, 32-bit floats; for data shaders read back exactly
    };

    /// Pixels are copied at creation, rows top to bottom, tightly packed.
    struct TextureDesc
    {
        u32 width = 0;
        u32 height = 0;
        TextureFormat format = TextureFormat::Rgba8;
        std::span<const std::byte> pixels;
        std::string_view label;
        /// Mip levels in `pixels`, one after another, each with the sides of the one before halved and rounded
        /// down; from 1 to most_levels. Filter::Linear reads between them as the texture shrinks on screen,
        /// Filter::Nearest only the first. Not for targets, nor for update_texture, which sets the first.
        u32 levels = 1;
        /// A texture passes draw into (PassDesc::target), with its own depth buffer and the screen's colour
        /// format, so every pipeline can draw into it. It takes no pixels and starts transparent.
        bool target = false;
        /// Targets only: their depth can be drawn with as well, through Device::depth_texture. It reads 0 at the
        /// near plane and 1 at the far plane, and 1 until something is drawn or copied into it.
        bool readable_depth = false;
    };

    /// The most mip levels a texture can have: halving stops once a side is one pixel.
    [[nodiscard]] constexpr u32 most_levels(u32 width, u32 height)
    {
        return static_cast<u32>(std::bit_width(std::min(width, height)));
    }

    /// The bytes of a texture's pixels, over its first `levels` mip levels (at most most_levels).
    [[nodiscard]] constexpr usize texture_bytes(u32 width, u32 height, TextureFormat format, u32 levels = 1)
    {
        usize texels = 0;
        for (u32 k = 0; k < levels && k < 32; ++k)
            texels += usize { width >> k } * (height >> k);
        return texels * (format == TextureFormat::Rgba32Float ? 16 : 4);
    }
    static_assert(texture_bytes(4, 2, TextureFormat::Rgba8, most_levels(4, 2)) == (8 + 2) * 4);

    enum class Filter : u8
    {
        Nearest,
        Linear, ///< Also between mip levels, and along the slant of surfaces seen edge on (kAnisotropy)
    };

    /// How many texels Filter::Linear reads along a surface seen at a slant, where the GPU can, so mip levels keep
    /// the ground sharp into the distance instead of blurring it. Chosen by eye: paths far off stay crisp. The lit
    /// shader keeps a copy.
    inline constexpr f32 kAnisotropy = 8.0f;

    enum class AddressMode : u8
    {
        Clamp,
        Repeat,
    };

    enum class IndexType : u8
    {
        U16,
        U32,
    };

    enum class VertexFormat : u8
    {
        Float2,
        Float3,
        Float4,
        UByte4Norm,
    };

    struct VertexAttribute
    {
        u32 location = 0;
        VertexFormat format = VertexFormat::Float3;
        u32 offset = 0;
    };

    inline constexpr usize kMaxVertexAttributes = 16; ///< The least Vulkan promises

    /// One interleaved vertex stream.
    struct VertexLayout
    {
        u32 stride = 0;
        std::span<const VertexAttribute> attributes;
    };

    /// Shader programs are chosen by what they do, not supplied as code: each backend implements every
    /// program in its own shading language (SPIR-V, Slang, C++ for a software rasteriser).
    enum class Shader : u8
    {
        /// Inputs: location 0 position (Float3), location 1 colour (Float4). Output: the colour, untextured.
        VertexColor,
        /// Inputs: location 0 position (Float2 or Float3), location 1 colour (Float4 or UByte4Norm), location 2
        /// texture coordinate (Float2). Output: texture sample times colour. Needs `DrawCommand::texture`.
        Textured,
        /// As Textured, but pixels under half opacity are discarded and the rest drawn opaque, so cut-out
        /// pictures (leaves, fences) can write depth without hiding what is behind their holes.
        TexturedCutout,
        /// As Textured, with location 3 the surface normal (Float3, any length), and the result lit by
        /// `DrawCommand::light`, sunlight held back where the light's shadow map says. Positions and normals are
        /// in world space. Both sides of a surface are lit as its normal says; a zero normal is lit as facing up.
        /// With a first extra texture (a tiling noise picture, park/ground/variation.hpp), its red channel,
        /// read at a few sizes over world x and z, makes the colour a little lighter or darker from place to
        /// place. A second extra texture is the texture's relief map (park/relief_maps.hpp), read as
        /// `SceneLight::surface_detail` says.
        Lit,
        /// Lit, with TexturedCutout's holes.
        LitCutout,
        /// Lit, for an object drawn at two levels of detail at once while the eye's distance from it runs through a
        /// band. Inputs as Lit, then location 4 the object's anchor and the distance the band starts at (Float4),
        /// and location 5 the distance it ends at and the side (Float2): 1 for the coarser level, which draws
        /// more of the pixels the farther through the band the eye is, -1 for the finer, which draws the rest. A
        /// transform without perspective draws both whole. Sides 2 and -2 do the same, tinted red and blue.
        LitCrossing,
        /// LitCrossing, with TexturedCutout's holes.
        LitCrossingCutout,
        /// Lit, over two pictures: the first extra texture, in place of the noise, is a second picture read at
        /// the same coordinate, which `DrawCommand::v_shift` moves for the first picture only, so the two run at
        /// their own speeds. Its colour, lit, is added to the result; its alpha multiplies the first's.
        LitLayerAdded,
        /// Lit, for a mirror-like surface: `DrawCommand::texture` is a picture of the surroundings, sky at the top,
        /// read where the way from the eye, bounced off the surface, points as the eye sees it (across for left
        /// and right, up for up), in place of the texture coordinate; and the sun glints off it. Without
        /// perspective, as if seen from above at the slant of a park view.
        LitChrome,
        /// LitCrossing, with LitChrome's look.
        LitCrossingChrome,
        /// A water surface. Inputs as Lit, with location 1's alpha how see-through the water is and location 2's
        /// first value the depth of water under the point. `DrawCommand::texture` is a tiling picture of waves
        /// whose red channel is read as height, and the extra textures are, in order: the scene mirrored in the
        /// surface, the scene behind the surface, that scene's depth, and the ripples (Rgba32Float, a column per
        /// ripple: its middle's x and z, ring radius and height, 0 for none, then its wave number and ring width;
        /// see park/water/ripples.hpp). Lit by `DrawCommand::light`, with `DrawCommand::water`. Draws without the
        /// pictures `water` says are missing.
        Water,
        /// The park's waterfalls (park/waterfall_mesh.hpp), each part a draw of its own. Inputs, pictures and
        /// packing as Water, with `DrawCommand::water`'s `fall_part` and `fall_detail`; of the extra textures only
        /// the scene behind and its depth are read, when `refraction` says they are given.
        Waterfall,
        /// A shape of ui/shape.hpp, shaded by its distance from the edge. Inputs: location 0 position (Float2),
        /// location 1 the point from the shape's middle then the shape's half width and height (Float4), 2 the
        /// corner radii (Float4), 3 softness, outline width, light width and ring width (Float4), 4 to 7 the
        /// top, bottom, outline and light colours (UByte4Norm). Lengths in pixels. No texture.
        Shape,
        /// One step of the glow round bright parts of the screen. Inputs as Textured. With colour alpha 1 it
        /// shrinks `DrawCommand::texture` by half, keeping the part above colour green (0 keeps all); with alpha 0
        /// it grows it with a tent of reads colour red texels apart. Times colour blue, opaque.
        Glow,
        /// Ambient occlusion worked out on the screen, one step of it a draw (app/scene/park/occlusion.hpp).
        /// Input: location 0 the position in clip space (Float2), drawn as is. The step and what it reads are
        /// in `DrawCommand::occlusion`; `DrawCommand::transform` is a matrix the step needs, not applied.
        Occlusion,
        /// Sunlight seen in the air, as shafts where shadows cross it (app/scene/park/glow.hpp). Inputs as Glow,
        /// with location 0 the position in clip space, drawn as is; colour red is the strength and green how far
        /// into the air it reads, in world units. `DrawCommand::transform` takes the screen's clip space to the
        /// world, not applied; the sun is `DrawCommand::light`'s. The extra textures are, in order: the screen's
        /// depth, the sun's shadow map and the view it was drawn with (`SceneLight::shadow_view`).
        Shafts,
        /// Water on the camera's lens (app/scene/park/lens.hpp), over a copy of the screen in `DrawCommand::texture`.
        /// Inputs as Textured, with location 0 the position in clip space; uv runs -1..1 across each drop, colour
        /// red is how much it shows, green 1 for a sheet of water, and blue and alpha its middle on the screen
        /// (0..1, y down). Alpha blended.
        LensDrops,
        /// The park's 3D view brought up to the screen's pixels (the Upscaling option; app/shaders/upscale.slang).
        /// Inputs as Textured. With colour alpha 1 it grows `DrawCommand::texture` to the size drawn, following its
        /// edges; with alpha 0 it sharpens it at its own size, by colour red (0 to 1). Opaque.
        Upscale,
    };

    /// Whether `shader` is one of the Lit family, which reads the light and the shadow.
    [[nodiscard]] constexpr bool lit_shader(Shader shader)
    {
        return shader == Shader::Lit || shader == Shader::LitCutout || shader == Shader::LitCrossing || shader == Shader::LitCrossingCutout || shader == Shader::LitLayerAdded || shader == Shader::LitChrome || shader == Shader::LitCrossingChrome;
    }

    enum class Topology : u8
    {
        Triangles,
        Lines,
    };

    enum class CullMode : u8
    {
        None,
        Back,
        Front,
    };

    enum class BlendMode : u8
    {
        Opaque,
        Alpha, ///< Straight (non-premultiplied) alpha
        Add,   ///< Added to what is there
        Faded, ///< Over what is there at PipelineDesc::fade of its strength, whatever its own alpha
    };

    [[nodiscard]] constexpr u32 primitive_count(Topology topology, u32 vertices)
    {
        return topology == Topology::Triangles ? vertices / 3 : vertices / 2;
    }

    struct PipelineDesc
    {
        Shader shader = Shader::VertexColor;
        VertexLayout layout;
        Topology topology = Topology::Triangles;
        CullMode cull = CullMode::None;
        BlendMode blend = BlendMode::Opaque;
        bool depth_test = true;
        bool depth_write = true;
        bool colour_write = true; ///< Without it, only depth is drawn
        f32 fade = 1;             ///< For BlendMode::Faded
        std::string_view label;
    };

    struct PassDesc
    {
        bool clear = true; ///< Without it, the pass keeps what earlier passes of the frame drew
        Color clear_color = hex("#000000");
        f32 clear_depth = 1.0f;
        /// A texture made as a target to draw into instead of the screen. It can be drawn with in later passes
        /// of the frame, and keeps what was drawn until it is drawn into again.
        TextureHandle target;
        /// With `target`: its depth starts as a copy of this target's instead of cleared. Both made with
        /// `readable_depth` and of one size; otherwise it is cleared as without.
        TextureHandle depth_from;
    };

    /// The light the Lit shaders shade with. Directions point towards the light; colours are linear and may go
    /// above 1.
    struct SceneLight
    {
        glm::vec3 sun_direction { 0.0f, 1.0f, 0.0f };
        glm::vec3 sun { 0.0f };    ///< On a surface facing the sun
        glm::vec3 sky { 1.0f };    ///< From above, on a surface facing up
        glm::vec3 ground { 0.0f }; ///< From below, on a surface facing down
        /// The sun's shadow: the depth of a target drawn from the sun, and a 5 by 3 Rgba32Float texture of how it
        /// was drawn, in its first row: the world-to-map transform's four columns, then texel size in world units
        /// and depth bias in map depth. Without both, nothing is in shadow. The texture's third row is the wind
        /// (see `sway`).
        TextureHandle shadow_map;
        TextureHandle shadow_view;
        /// The Lit shaders only: an older shadow, drawn as the second row of `shadow_view` says, mixed in with
        /// `shadow_before` (0 to 1) of the weight, so the shadow moves smoothly between two drawings of it.
        TextureHandle shadow_map_before;
        f32 shadow_before = 0;
        /// The Lit shaders only: lamps, each lighting what is round it, fading to nothing at its reach. An
        /// Rgba32Float texture `park::kLampTexelsAcross` texels wide, read as one run of texels row after row (see
        /// park/lamp_grid.hpp, which fills it):
        ///  - 0: the grid's corner (world x, z), its cell size, and its cells along x;
        ///  - 1: its cells along z, the number of lamps, and where the grid's cells start;
        ///  - from 2, two per lamp: its middle (world x, y, z) and reach; its colour, times its strength;
        ///  - then per cell, row by row along x, `park::kLampsPerCell / 4` texels of the numbers of the lamps that reach
        ///    into it, ended by -1 when fewer.
        /// Without it, no lamp is lit.
        TextureHandle lamps;
        /// Haze: far surfaces fade towards this colour (each channel 0 to 1), more the further they are from the
        /// eye. None when `haze_rate` is 0.
        glm::vec3 haze { 0.0f };
        f32 haze_rate = 0; ///< How quickly, per world unit beyond the haze's start
        /// The Lit shaders only: 0 the textures as they are; 1 a fine grain where a texel spans several pixels;
        /// 2 also, near the eye, the surface lit as bumped by its texture's relief map, with its hollows dark,
        /// its bumps' short shadows and the texture shifted by the map's depth. Draws without a relief map get
        /// only the grain.
        i32 surface_detail = 0;
        /// The Lit shaders only: a ghost's look. The vertex colour alone, times `sky`, with no other light and no
        /// haze; the texture gives only its alpha, and the surface shows more see-through where it faces the eye.
        bool ghost = false;
        /// The Lit shaders only: nearly clear pixels left out, so a blended picture with clear parts (a path laid
        /// on the grass) writes no depth there for the shading and shadows that read it.
        bool cut_clear = false;
        /// The Lit shaders only: only depth is wanted, as in a shadow map. The picture is read only for the pixels a
        /// cut-out or `cut_clear` leaves out, and nothing is lit.
        bool depth_only = false;
        /// The Lit shaders only: plants sway (park::GroundVertex::sway) in the wind the first texel of
        /// `shadow_view`'s third row holds: the way it blows across x and z, its strength (0 to 1), and how far
        /// through its loop it is (0 to 1). Needs `shadow_view`, but not `shadow_map`.
        bool sway = false;
    };

    /// What the Water shader needs besides its light and pictures.
    struct WaterView
    {
        glm::vec3 eye { 0.0f }; ///< Where the surface is seen from, in world space
        f32 time = 0;           ///< Seconds; moves the waves
        f32 near = 1;           ///< Of the projection in `DrawCommand::transform`, to read depth back as distance
        f32 far = 2;
        bool reflection = false; ///< The mirrored scene is given
        bool refraction = false; ///< The scene behind and its depth are given
        bool waves = false;      ///< Ruffle the surface with the wave picture
        bool foam = false;       ///< Faint foam in shallows and on ripple crests
        bool ripples = false;    ///< The ripple picture is given
        bool shafts = false;     ///< Sunlight seen in the water, in rays from the caustics; needs `waves`
        /// The eye is under water: the draw is one quad over the view, which fogs and dims the scene behind it
        /// with the water the line of sight crosses. Its vertices carry the water's colour and, as their depth,
        /// the height of the surface over the eye.
        bool underwater = false;
        /// A slide's flowing water (park/water/flow.hpp): its vertices are an object's, and the texture is its
        /// picture, moved along its v by `DrawCommand::v_shift`. Neither the mirror nor the scene behind is read.
        bool flow = false;
        /// For the Waterfall shader: which part of the falls is drawn (park::FallPart, as its number) and how much
        /// of their look is worked out (park::WaterfallDetail, as its number, 0 to 3).
        i32 fall_part = 0;
        i32 fall_detail = 0;
    };

    /// What the Occlusion shader needs. Depths are as the depth buffer holds them, 0 near to 1 far.
    struct OcclusionStep
    {
        enum class Kind : u8
        {
            /// How open to the sky each pixel is (1 open, 0 shut in), from the depth in `DrawCommand::texture`,
            /// by looking for the horizon round it in a few directions on the screen (ground truth ambient
            /// occlusion). The directions and steps turn from pixel to pixel over 4 by 4 pixels, and from
            /// `frame` to frame. `transform`: clip to eye space.
            Trace,
            /// The traced picture in `texture` averaged over 4 by 4 pixels, which evens out the turning, leaving
            /// out pixels much nearer or farther; the depth is the first extra texture.
            Blur,
            /// The averaged picture in `texture` mixed with the last frame's result (the first extra texture)
            /// where the same surface was seen then: `transform` takes this frame's clip space to the last's, and
            /// the second and third extra textures are this frame's depth and the last's.
            Blend,
            /// Darkens what is drawn by the result in `texture`. Needs BlendMode::Alpha.
            Apply,
        };
        Kind kind = Kind::Trace;
        u32 frame = 0;
        f32 radius = 1;   ///< Trace: how far round a point is looked at, in world units
        f32 strength = 1; ///< Apply: 0 none to 1 full
        f32 history = 0;  ///< Blend: the last frame's share; 0 when there is none
        /// The two numbers of the projection that give depth from the eye: depth = b / (stored - a).
        glm::vec2 depth_terms { 0.0f, 1.0f };
    };

    /// How many pictures a draw can take besides DrawCommand::texture.
    inline constexpr usize kExtraTextures = 6;

    /// One draw. With `indices` set, `count` and `first` count indices, otherwise vertices.
    struct DrawCommand
    {
        PipelineHandle pipeline;
        BufferSlice vertices;
        BufferSlice indices;
        IndexType index_type = IndexType::U16;
        u32 count = 0;
        u32 first = 0;
        i32 vertex_offset = 0;        ///< Added to each index; indexed draws only
        glm::mat4 transform { 1.0f }; ///< Object to clip space
        TextureHandle texture;        ///< For shaders that sample one
        Filter filter = Filter::Nearest;
        AddressMode address = AddressMode::Clamp;
        SceneLight light;           ///< For the Lit shaders
        math::TextureShift v_shift; ///< For the Lit shaders and flowing Water: added to the texture's v
        /// For shaders that read more than one picture, bound after `texture` with the same sampler. A missing one
        /// reads as `texture`.
        std::array<TextureHandle, kExtraTextures> extra_textures { };
        WaterView water;         ///< For the Water shader
        OcclusionStep occlusion; ///< For the Occlusion shader
    };

    /// What the screen showed: `size.width * size.height` pixels in row order, top row first, 4 bytes each:
    /// red, green, blue and alpha, opaque.
    struct ScreenPixels
    {
        Extent size;
        std::vector<u8> rgba;
    };

    /// Counters for one finished frame.
    struct FrameStats
    {
        u32 passes = 0;
        u32 draws = 0;
        u64 primitives = 0;
        u64 transient_bytes = 0; ///< Allocated with `allocate_transient`
        u32 buffers = 0;         ///< Alive as the frame ended
        u32 pipelines = 0;
        u32 textures = 0;
    };

} // namespace rct3::render
