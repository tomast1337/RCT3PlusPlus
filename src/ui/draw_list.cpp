// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/draw_list.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/shape.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <utility>

namespace rct3::ui
{

    namespace
    {

        f32 snap(f32 v)
        {
            return std::floor(v + 0.5f);
        }

        Rect snapped(Rect r, f32 scale)
        {
            return { snap(r.x0 * scale), snap(r.y0 * scale), snap(r.x1 * scale), snap(r.y1 * scale) };
        }

        f32 lerp(f32 a, f32 b, f32 t)
        {
            return a + (b - a) * t;
        }

        Color lerp(Color a, Color b, f32 t)
        {
            const auto mix = [t](u8 x, u8 y) { return static_cast<u8>(std::lround(lerp(static_cast<f32>(x), static_cast<f32>(y), t))); };
            return { mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a) };
        }

        // Colour of the gradient at fractions (fx, fy) of the rectangle, measured from the top-left.
        Color sample(CornerColors c, f32 fx, f32 fy)
        {
            return lerp(lerp(c.top_left, c.top_right, fx), lerp(c.bottom_left, c.bottom_right, fx), fy);
        }

        std::array<u8, 4> packed(Color c)
        {
            return { c.r, c.g, c.b, c.a };
        }

        // Two triangles over a quad's corners, clockwise from the top-left.
        constexpr std::array<u32, 6> kQuadCorners = { 0, 1, 2, 0, 2, 3 };

    } // namespace

    Rect intersect(Rect a, Rect b)
    {
        return { std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1) };
    }

    void DrawList::recolour_since(Mark from, Color shade)
    {
        const auto toward = [&](u8 c, u8 to) { return static_cast<u8>((c * (255 - shade.a) + to * shade.a) / 255); };
        const auto recolour = [&](std::array<u8, 4>& c) { c = { toward(c[0], shade.r), toward(c[1], shade.g), toward(c[2], shade.b), c[3] }; };
        for (Vertex& v : std::span(vertices_).subspan(from.vertices))
            recolour(v.color);
        for (ShapeVertex& v : std::span(shape_vertices_).subspan(from.shape_vertices))
        {
            recolour(v.top);
            recolour(v.bottom);
            recolour(v.outline);
            recolour(v.light);
        }
    }

    void DrawList::squeeze_since(Mark from, Rect around, f32 factor)
    {
        const f32 mx = (around.x0 + around.x1) / 2 * scale_;
        const f32 my = (around.y0 + around.y1) / 2 * scale_;
        // A shape keeps its own measures: drawn on a smaller quad, it comes out smaller, corners and all.
        const auto squeeze = [&](f32& x, f32& y) {
            x = mx + (x - mx) * factor;
            y = my + (y - my) * factor;
        };
        for (Vertex& v : std::span(vertices_).subspan(from.vertices))
            squeeze(v.x, v.y);
        for (ShapeVertex& v : std::span(shape_vertices_).subspan(from.shape_vertices))
            squeeze(v.x, v.y);
    }

    void DrawList::clear()
    {
        vertices_.clear();
        shape_vertices_.clear();
        indices_.clear();
        batches_.clear();
        clips_.clear();
    }

    void DrawList::fill(Rect rect, Color color)
    {
        quad(rect, 0, { }, { color, color, color, color });
    }

    void DrawList::gradient(Rect rect, CornerColors colors)
    {
        quad(rect, 0, { }, colors);
    }

    void DrawList::image(Rect rect, TextureId texture, Rect uv, Color tint)
    {
        quad(rect, texture, uv, { tint, tint, tint, tint });
    }

    void DrawList::quad(Rect rect, TextureId texture, Rect uv, CornerColors colors)
    {
        const Rect full = snapped(rect, scale_);
        if (full.empty())
            return;
        const Rect visible = clips_.empty() ? full : intersect(full, clips_.back());
        if (visible.empty())
            return;

        // Where the visible part starts and ends as fractions of the whole rectangle; texture coordinates
        // and colours are cut at the same fractions so the visible part looks as it did uncut.
        const f32 fx0 = (visible.x0 - full.x0) / full.width();
        const f32 fx1 = (visible.x1 - full.x0) / full.width();
        const f32 fy0 = (visible.y0 - full.y0) / full.height();
        const f32 fy1 = (visible.y1 - full.y0) / full.height();
        const f32 u0 = lerp(uv.x0, uv.x1, fx0);
        const f32 u1 = lerp(uv.x0, uv.x1, fx1);
        const f32 v0 = lerp(uv.y0, uv.y1, fy0);
        const f32 v1 = lerp(uv.y0, uv.y1, fy1);

        const auto base = static_cast<u32>(vertices_.size());
        vertices_.push_back({ visible.x0, visible.y0, packed(sample(colors, fx0, fy0)), u0, v0 });
        vertices_.push_back({ visible.x1, visible.y0, packed(sample(colors, fx1, fy0)), u1, v0 });
        vertices_.push_back({ visible.x1, visible.y1, packed(sample(colors, fx1, fy1)), u1, v1 });
        vertices_.push_back({ visible.x0, visible.y1, packed(sample(colors, fx0, fy1)), u0, v1 });

        add_indices(BatchKind::Quads, texture, base, kQuadCorners);
    }

    void DrawList::disc_image(Rect rect, TextureId texture, Rect uv, Color tint)
    {
        // Enough sides that the edge looks round at the sizes the interface draws.
        constexpr i32 kSides = 48;
        const Rect full = snapped(rect, scale_);
        if (full.empty())
            return;
        if (!clips_.empty())
        {
            const Rect& c = clips_.back();
            if (full.x0 < c.x0 || full.y0 < c.y0 || full.x1 > c.x1 || full.y1 > c.y1)
                return;
        }
        const auto colour = packed(tint);
        const auto at = [&](f32 fx, f32 fy) { return Vertex { lerp(full.x0, full.x1, fx), lerp(full.y0, full.y1, fy), colour, lerp(uv.x0, uv.x1, fx), lerp(uv.y0, uv.y1, fy) }; };
        const auto base = static_cast<u32>(vertices_.size());
        vertices_.push_back(at(0.5f, 0.5f));
        for (i32 i = 0; i < kSides; ++i)
        {
            const f32 angle = 2 * std::numbers::pi_v<f32> * static_cast<f32>(i) / kSides;
            vertices_.push_back(at(0.5f + 0.5f * std::cos(angle), 0.5f + 0.5f * std::sin(angle)));
        }
        std::array<u32, 3 * kSides> fan { };
        for (u32 i = 0; i < kSides; ++i)
        {
            fan[3 * i] = 0;
            fan[3 * i + 1] = 1 + i;
            fan[3 * i + 2] = 1 + (i + 1) % kSides;
        }
        add_indices(BatchKind::Quads, texture, base, fan);
    }

    void DrawList::shape(const Shape* shape)
    {
        const ShapeMetrics m = shape_metrics(shape, scale_);
        if (m.half_width <= 0 || m.half_height <= 0)
            return;
        const f32 cx = (shape->rect.x0 + shape->rect.x1) / 2 * scale_;
        const f32 cy = (shape->rect.y0 + shape->rect.y1) / 2 * scale_;
        // Out to whole pixels past the soft edge, so no coloured pixel is cut off.
        const f32 margin = shape_margin(&m);
        const Rect full { std::floor(cx - m.half_width - margin), std::floor(cy - m.half_height - margin), std::ceil(cx + m.half_width + margin), std::ceil(cy + m.half_height + margin) };
        const Rect visible = clips_.empty() ? full : intersect(full, clips_.back());
        if (visible.empty())
            return;

        ShapeVertex v;
        v.radii = { m.corners.top_left, m.corners.top_right, m.corners.bottom_right, m.corners.bottom_left };
        v.edge = { m.softness, m.outline_width, m.light_width, m.ring };
        v.top = packed(shape->top);
        v.bottom = packed(shape->bottom);
        v.outline = packed(shape->outline);
        v.light = packed(shape->light);
        v.cut = { m.cut_x, m.cut_y, m.cut_radius, 0 };
        v.fill = { m.fill_from, m.fill_to };
        const auto base = static_cast<u32>(shape_vertices_.size());
        for (const auto& [x, y] : { std::pair { visible.x0, visible.y0 }, { visible.x1, visible.y0 }, { visible.x1, visible.y1 }, { visible.x0, visible.y1 } })
        {
            v.x = x;
            v.y = y;
            v.local = { x - cx, y - cy, m.half_width, m.half_height };
            shape_vertices_.push_back(v);
        }
        add_indices(BatchKind::Shapes, 0, base, kQuadCorners);
    }

    void DrawList::polygon(std::span<const std::array<f32, 2>> corners, Color color)
    {
        using Corner = std::array<f32, 2>;
        std::vector<Corner> kept;
        kept.reserve(corners.size());
        for (const Corner& c : corners)
            kept.push_back({ c[0] * scale_, c[1] * scale_ });
        if (!clips_.empty())
        {
            // Cut by each side of the clip in turn, keeping the part inside it.
            const Rect& clip = clips_.back();
            const auto cut = [&](i32 axis, f32 edge, bool keep_below) {
                std::vector<Corner> out;
                const auto inside = [&](const Corner& c) { return keep_below ? c.at(axis) <= edge : c.at(axis) >= edge; };
                for (usize i = 0; i < kept.size(); ++i)
                {
                    const Corner& a = kept[i];
                    const Corner& b = kept[(i + 1) % kept.size()];
                    if (inside(a))
                        out.push_back(a);
                    if (inside(a) != inside(b))
                    {
                        const f32 t = (edge - a.at(axis)) / (b.at(axis) - a.at(axis));
                        out.push_back({ lerp(a[0], b[0], t), lerp(a[1], b[1], t) });
                    }
                }
                kept = std::move(out);
            };
            cut(0, clip.x0, false);
            cut(0, clip.x1, true);
            cut(1, clip.y0, false);
            cut(1, clip.y1, true);
        }
        if (kept.size() < 3)
            return;
        const auto base = static_cast<u32>(vertices_.size());
        for (const Corner& c : kept)
            vertices_.push_back({ c[0], c[1], packed(color), 0, 0 });
        // A fan from the first corner covers a convex polygon.
        std::vector<u32> fan;
        for (u32 i = 1; i + 1 < kept.size(); ++i)
            fan.insert(fan.end(), { 0, i, i + 1 });
        add_indices(BatchKind::Quads, 0, base, fan);
    }

    void DrawList::add_indices(BatchKind kind, TextureId texture, u32 base, std::span<const u32> corners)
    {
        if (batches_.empty() || batches_.back().texture != texture || batches_.back().kind != kind)
            batches_.push_back({ texture, static_cast<u32>(indices_.size()), 0, kind });
        for (const u32 i : corners)
            indices_.push_back(base + i);
        batches_.back().index_count += static_cast<u32>(corners.size());
    }

    bool DrawList::push_clip(Rect rect)
    {
        const Rect r = snapped(rect, scale_);
        clips_.push_back(clips_.empty() ? r : intersect(r, clips_.back()));
        return !clips_.back().empty();
    }

    void DrawList::pop_clip()
    {
        assert(!clips_.empty() && "pop_clip without push_clip");
        if (!clips_.empty())
            clips_.pop_back();
    }

    std::optional<const Rect&> DrawList::clip() const
    {
        return clips_.empty() ? std::nullopt : core::maybe(&clips_.back());
    }

} // namespace rct3::ui
