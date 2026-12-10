// SPDX-License-Identifier: GPL-3.0-or-later
//
// The software backend's rasteriser. Draws are queued into a batch as they come. When the batch is drawn (its
// pass ends, or sooner once it is big), the queued draws are run through their vertex stage and their triangles
// clipped (near and far planes, and a wide band round the screen), culled and set up, on a few threads at once,
// each taking runs of a draw's triangles; the runs are put back in the order they were drawn. Then the target is
// cut into tiles, each tile takes the triangles that touch it in that order, so the result is as one thread
// would draw it. Depth is tested before the fragment stage and written after it, which a discard skips.
#pragma once

#include "core/function_ref.hpp"
#include "core/types.hpp"
#include "render/device.hpp"
#include "render/shader_inputs.hpp"
#include "render/software/texture.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>

namespace rct3::render::software
{

    /// The most numbers a vertex stage hands its fragment stage (the Shape program's).
    inline constexpr usize kMaxVaryings = 34;

    struct DrawState;

    /// One pixel a triangle covers, as the fragment stage sees it.
    struct Fragment
    {
        /// The pixel's middle (x, y, from the target's top-left corner), its depth, and 1 over the clip w.
        glm::vec4 position { 0.0f };
        std::span<const f32> varyings;
        const f32* planes = nullptr; ///< The triangle's: three a varying, for neighbours' values
        glm::vec2 origin { 0.0f };   ///< Where the planes are measured from

        /// Varying `i` one pixel over (`dx`, `dy`), as the GPU's derivatives take it.
        [[nodiscard]] f32 neighbour(usize i, f32 dx, f32 dy) const
        {
            const glm::vec2 at = glm::vec2(position) + glm::vec2(dx, dy) - origin;
            // The 1 / w plane comes last.
            const f32* w = planes + varyings.size() * 3;
            const f32* p = planes + i * 3;
            return (p[0] + p[1] * at.x + p[2] * at.y) / (w[0] + w[1] * at.x + w[2] * at.y);
        }

        /// How varyings `i` to `i + N` change to the next pixel across (`dx` 1) or down (`dy` 1).
        template<usize N> [[nodiscard]] glm::vec<N, f32> change(usize i, f32 dx, f32 dy) const
        {
            glm::vec<N, f32> d { };
            for (usize k = 0; k < N; ++k)
                d[static_cast<glm::length_t>(k)] = neighbour(i + k, dx, dy) - varyings[i + k];
            return d;
        }
    };

    /// A program's stages. The vertex stage reads attributes by location (missing ones read (0, 0, 0, 1)) and
    /// fills the clip position and `varyings` numbers; the fragment stage returns false to discard the pixel.
    using VertexStage = void (*)(const DrawState* draw, std::span<const glm::vec4> attributes, glm::vec4* clip, std::span<f32> varyings);
    using FragmentStage = bool (*)(const DrawState* draw, const Fragment* fragment, glm::vec4* colour);

    struct Program
    {
        VertexStage vertex = nullptr; ///< None for programs this backend does not draw
        FragmentStage fragment = nullptr;
        u32 varyings = 0;
        /// Reads what every pixel of a draw needs from its textures into the draw, once (DrawState::sun_views).
        void (*prepare)(DrawState* draw) = nullptr;
    };

    inline constexpr usize kMaxAttributes = 10;

    /// Everything a draw's triangles need once its call has returned.
    struct DrawState
    {
        Program program;
        BlendMode blend = BlendMode::Opaque;
        bool depth_test = true;
        bool depth_write = true;
        bool colour_write = true;
        /// False when only which pixels are drawn matters, not their colour (Texture::colour_read).
        bool shade = true;
        f32 fade = 1;
        ShaderConstants constants;
        /// The draw's texture, then the extras in the order the program reads them (render/shader_inputs.hpp).
        std::optional<const Texture&> texture;
        std::array<std::optional<const Texture&>, kExtraTextures> extras { };
        Filter filter = Filter::Nearest;
        AddressMode address = AddressMode::Clamp;
        glm::vec4 eye { 0.0f }; ///< Where the transform's eye is, w 1; w 0 without perspective
        ScreenView viewport;    ///< Where clip space lands on the target
        ScreenView scissor;     ///< What may be drawn
        Extent target;          ///< The target's size
        /// The sun's views and their extra numbers, as the shadow maps were drawn under, read from their texture
        /// by Program::prepare.
        std::array<glm::mat4, 2> sun_views { };
        std::array<glm::vec4, 2> sun_view_more { };
    };

    /// Where one draw's vertices come from.
    struct VertexSource
    {
        std::span<const std::byte> vertices; ///< From the draw's offset on
        std::span<const std::byte> indices;  ///< From the draw's offset on; empty for a draw without
        IndexType index_type = IndexType::U16;
        u32 count = 0;
        u32 first = 0;
        i32 vertex_offset = 0;
        VertexLayout layout;
    };

    /// The triangles of draws not drawn yet, all into one target. Reused from batch to batch.
    struct Batch
    {
        struct Triangle
        {
            u32 draw = 0;
            u32 planes = 0; ///< Where its planes start in `planes`
            i32 x0 = 0;     ///< The pixels it may cover, x0 <= x < x1
            i32 y0 = 0;
            i32 x1 = 0;
            i32 y1 = 0;
            glm::vec2 origin { 0.0f };          ///< Its first corner; edges and planes are measured from it
            std::array<glm::vec3, 3> edges { }; ///< a, b, c of each: a x + b y + c, positive inside
            std::array<bool, 3> top_left { };   ///< Pixels exactly on the edge are its
            glm::vec3 depth { 0.0f };           ///< Value at the origin and change per pixel across and down
        };

        /// A draw whose vertex stage has not run yet. Its source must stay readable until it runs.
        struct Queued
        {
            u32 draw = 0; ///< In `draws`
            VertexSource source;
            CullMode cull = CullMode::None;
            bool valid = false;
            bool shared = false; ///< Its vertices were run once each, into `vertices`
            i64 lowest = 0;      ///< Its first vertex
        };

        /// A run of one queued draw's triangles, set up on one thread, then copied into place.
        struct Part
        {
            u32 queued = 0;
            u32 first = 0; ///< Its first index into the draw, and how many
            u32 count = 0;
            usize triangles_at = 0; ///< Where it goes in `triangles` and `planes`
            usize planes_at = 0;
            std::vector<Triangle> triangles;
            std::vector<f32> planes;
        };

        std::vector<DrawState> draws;
        std::vector<Queued> queued;
        usize queued_triangles = 0; ///< Before clipping and culling
        std::vector<Triangle> triangles;
        /// Per triangle, per varying then 1 / w: the value over w at the origin and its changes across and down.
        std::vector<f32> planes;
        std::vector<std::vector<f32>> vertices; ///< Scratch: by queued draw, its vertices after their stage
        std::vector<Part> parts;                ///< Scratch, only the first ones in use
        std::vector<std::vector<u32>> tiles;

        [[nodiscard]] bool empty() const
        {
            return triangles.empty() && queued.empty();
        }
        void clear()
        {
            draws.clear();
            queued.clear();
            queued_triangles = 0;
            triangles.clear();
            planes.clear();
        }
    };

    /// A few threads that run one job over many items at once. The caller's thread takes items too.
    class WorkerPool
    {
    public:
        explicit WorkerPool(u32 threads);
        ~WorkerPool();
        WorkerPool(const WorkerPool&) = delete;
        WorkerPool& operator=(const WorkerPool&) = delete;

        /// Runs `job` once for each of `0..count`, in no set order, and returns when all are done.
        void run(u32 count, std::function_ref<void(u32)> job);

    private:
        void work();
        void take_items();

        std::vector<std::jthread> threads_;
        std::mutex mutex_;
        std::condition_variable wake_;
        std::condition_variable done_;
        u64 round_ = 0;
        u32 busy_ = 0;
        bool stopping_ = false;
        std::optional<std::function_ref<void(u32)>> job_;
        u32 count_ = 0;
        std::atomic<u32> next_ { 0 };
    };

    /// Queues `draw` into `batch`. What `source` reads must stay as it is until the batch's draws are set up.
    void queue_draw(Batch* batch, const DrawState* draw, const VertexSource* source, CullMode cull);

    /// Runs the queued draws' vertex stages and sets up their triangles, on `pool`'s threads.
    void set_up_queued(Batch* batch, WorkerPool* pool);

    /// Sets up what is queued, draws `batch` into `target` and empties it.
    void draw_batch(Batch* batch, Texture* target, WorkerPool* pool);

} // namespace rct3::render::software
