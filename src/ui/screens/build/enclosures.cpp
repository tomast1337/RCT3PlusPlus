// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/enclosures.hpp"

#include "core/types.hpp"
#include "ui/screens/build/paths.hpp"
#include "ui/shape.hpp"
#include "ui/skin/library.hpp"

#include <algorithm>

namespace rct3::ui::screens::build
{

    namespace
    {
        // The tabs' pictures and help, in the order of EnclosurePage; viewing galleries are not built yet.
        constexpr std::array<std::string_view, 4> kTabIcons { "EnclosureMaster_FenceIcon", "EnclosureMaster_ShelterIcon", "EnclosureMaster_GalleryIcon", "AnimalItems_General_Icon" };
        constexpr std::array<std::string_view, 4> kTabHelp { "EnclosureMaster_FenceTT", "EnclosureMaster_ShelterTT", "EnclosureMaster_GalleryTT", "EnclosureMaster_ItemsTT" };
        constexpr std::array<bool, 4> kTabBuilt { true, true, false, true };

        Point middle_of(Rect r)
        {
            return { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
        }
    } // namespace

    EnclosurePanel::EnclosurePanel(std::string name, EnclosurePanelStyle style, const StringTable* strings)
        : Widget(std::move(name))
        , style_(std::move(style))
        , strings_(*strings)
    {
        // Spans the screen so its parts can sit by its corner; it lets the pointer through elsewhere.
        placement = fill();
        body_ = &add<Widget>("body");
        status_ = &add<widgets::Label>("status", std::u16string { }, font::FontRole::Small);
        status_->style.colour = style_.text_colour;
        status_->style.vertical = Align::Centre;
        close_ = &add<widgets::Button>("close", std::string { }, style_.close_icon);
        close_->placement = bottom_left(enclosure_panel::kCloseLeft, style_.bottom - info::info_panel::kDiscMargin + enclosure_panel::kCloseBottom, info::info_panel::kCloseSize, info::info_panel::kCloseSize);
        hide_ = &add<widgets::Button>("hide", std::string { }, style_.hide_icon);
        hide_->icon_scale = 0.5f; // The arrow's picture is twice the band's room
        const auto ring_button = [&](std::string name, std::string icon, std::string_view help) -> widgets::Button& {
            widgets::Button& b = add<widgets::Button>(std::move(name), style_.tab_face, std::move(icon));
            b.tooltip = std::u16string(strings_.get(help));
            b.swell = { (info::info_panel::kTabGrown - info::info_panel::kTabSize) / 2 };
            b.icon_scale = info::info_panel::kTabSize / info::info_panel::kIconSize;
            return b;
        };
        for (usize i = 0; i < tabs_.size(); ++i)
        {
            widgets::Button& b = ring_button(std::string(kTabIcons[i]), std::string(kTabIcons[i]), kTabHelp[i]);
            b.toggle = true;
            b.enabled = kTabBuilt[i];
            tabs_[i] = &b;
        }
        walk_ = &ring_button("walking_tiles", style_.walk_icon, "ToggleEnclosureWalkInfo_TT");
        walk_->toggle = true; // Lit while the tiles show; the scene keeps it as the view menu's switch
        turn_ = &ring_button("turn", style_.turn_icon, "ATE_TT_Rotate");
        visible = false;
    }

    void EnclosurePanel::show(std::vector<EnclosureChoice> fences, std::vector<EnclosureChoice> houses, std::vector<EnclosureChoice> toys)
    {
        fences_ = std::move(fences);
        houses_ = std::move(houses);
        toys_ = std::move(toys);
        visible = true;
        closed_ = false;
        fence_ = 0;
        picked_ = fences_.empty() ? std::nullopt : std::optional(EnclosurePick { });
        changed_ = true;
        open(EnclosurePage::Fences);
    }

    void EnclosurePanel::hide()
    {
        visible = false;
    }

    void EnclosurePanel::open(std::optional<EnclosurePage> page)
    {
        page_ = page;
        for (const widgets::Button* b : choices_)
            (void)body_->remove(b);
        choices_.clear();
        for (const EnclosureChoice& c : choices_of(page_))
        {
            // On the tabs' round face, as in the game.
            widgets::Button& b = body_->add<widgets::Button>(c.icon, style_.tab_face, c.icon);
            b.tooltip = c.help;
            b.icon_fit = enclosure_panel::kCell - 8;
            b.swell = { 2 };
            choices_.push_back(&b);
        }
        for (usize i = 0; i < tabs_.size(); ++i)
            tabs_[i]->on = page_ == static_cast<EnclosurePage>(i);
        walk_->visible = page_ == EnclosurePage::Fences;
        turn_->visible = page_ == EnclosurePage::Houses;
        place();
    }

    Point EnclosurePanel::body_size() const
    {
        if (choices_.empty())
            return { 0, 0 };
        const usize rows = page_ == EnclosurePage::Fences ? 1 : enclosure_panel::kRows;
        const auto columns = (choices_.size() + rows - 1) / rows;
        return { enclosure_panel::kCell * static_cast<f32>(columns), enclosure_panel::kCell * static_cast<f32>(rows) };
    }

    Rect EnclosurePanel::disc() const
    {
        const Rect r = rect();
        const f32 left = r.x0 + info::info_panel::kDiscMargin;
        const f32 bottom = r.y1 - style_.bottom;
        return { left, bottom - info::info_panel::kDisc, left + info::info_panel::kDisc, bottom };
    }

    Rect EnclosurePanel::strip() const
    {
        const Point body = body_size();
        const Rect d = disc();
        const f32 left = d.x1 - info::info_panel::kStripOverlap;
        const f32 width = std::max(enclosure_panel::kBodyLeft + body.x + enclosure_panel::kBodyRight + style_.coded.strip_shadow, info::info_panel::kStripNarrowest);
        return { left, d.y0, left + width, d.y0 + info::info_panel::kStripHeight };
    }

    void EnclosurePanel::place()
    {
        const Rect r = rect();
        const Rect d = disc();
        const Point centre { (d.x0 + d.x1) / 2 - r.x0, (d.y0 + d.y1) / 2 - r.y0 };
        const auto on_ring = [&](widgets::Button* b, i32 slot) {
            const Point at = footpath_tab_offset(slot);
            b->placement = top_left(centre.x + at.x - info::info_panel::kTabSize / 2, centre.y + at.y - info::info_panel::kTabSize / 2, info::info_panel::kTabSize, info::info_panel::kTabSize);
        };
        for (usize i = 0; i < tabs_.size(); ++i)
            on_ring(tabs_[i], enclosure_panel::kTabSlots[i]);
        on_ring(walk_, enclosure_panel::kToolSlot);
        on_ring(turn_, enclosure_panel::kToolSlot);
        const Rect s = strip();
        const Point body = body_size();
        // The fences' single row stands in the middle of the strip's height, as in the game.
        const f32 top = page_ == EnclosurePage::Fences ? (info::info_panel::kStripHeight + style_.coded.band_height - style_.coded.strip_shadow - body.y) / 2 : enclosure_panel::kBodyTop;
        body_->placement = top_left(s.x0 - r.x0 + enclosure_panel::kBodyLeft, s.y0 - r.y0 + top, body.x, body.y);
        const f32 status_left = info::info_panel::kStripOverlap + enclosure_panel::kStatusGap;
        status_->placement = top_left(s.x0 - r.x0 + status_left, s.y0 - r.y0, std::max(0.0f, s.width() - status_left - enclosure_panel::kBodyRight - info::info_panel::kHideSize), style_.coded.band_height);
        status_->visible = hide_->visible = page_.has_value();
        hide_->placement = top_left(s.x1 - r.x0 - style_.coded.strip_shadow - info::info_panel::kHideInset - info::info_panel::kHideSize, s.y0 - r.y0 + (style_.coded.band_height - info::info_panel::kHideSize) / 2, info::info_panel::kHideSize, info::info_panel::kHideSize);
        // Down the columns, so the first two pictures stand one over the other.
        const usize rows = page_ == EnclosurePage::Fences ? 1 : enclosure_panel::kRows;
        for (usize i = 0; i < choices_.size(); ++i)
        {
            const auto column = static_cast<f32>(i / rows);
            const auto row = static_cast<f32>(i % rows);
            choices_[i]->placement = top_left(column * enclosure_panel::kCell + 2, row * enclosure_panel::kCell + 2, enclosure_panel::kCell - 4, enclosure_panel::kCell - 4);
        }
    }

    bool EnclosurePanel::covers(Point p) const
    {
        const Point m = middle_of(disc());
        const f32 radius = info::info_panel::kDisc / 2;
        const f32 dx = p.x - m.x;
        const f32 dy = p.y - m.y;
        return dx * dx + dy * dy <= radius * radius || (page_ && contains(strip(), p));
    }

    void EnclosurePanel::update(const UpdateContext&)
    {
        // The parts follow the screen's corner.
        place();
        if (close_->take_click())
        {
            hide();
            closed_ = true;
            return;
        }
        if (hide_->take_click())
        {
            open(std::nullopt);
            return;
        }
        walk_->icon = walk_->on ? style_.walk_on_icon : style_.walk_icon;
        for (usize i = 0; i < tabs_.size(); ++i)
            if (tabs_[i]->take_click())
            {
                const auto page = static_cast<EnclosurePage>(i);
                open(page);
                // Opening the fences' tab puts the fence last picked out again.
                if (page == EnclosurePage::Fences && fence_ < fences_.size() && picked_ != EnclosurePick { .page = page, .choice = fence_ })
                {
                    picked_ = EnclosurePick { .page = page, .choice = fence_ };
                    changed_ = true;
                }
                return;
            }
        status_->text.clear();
        if (page_)
            status_->text = std::u16string(strings_.get(kTabHelp[static_cast<usize>(*page_)]));
        const std::vector<EnclosureChoice>& shown = choices_of(page_);
        for (usize i = 0; i < choices_.size(); ++i)
        {
            if (choices_[i]->hovered())
                status_->text = shown[i].help;
            if (choices_[i]->take_click())
            {
                picked_ = EnclosurePick { .page = *page_, .choice = i };
                if (page_ == EnclosurePage::Fences)
                    fence_ = i;
                changed_ = true;
            }
        }
    }

    const std::vector<EnclosureChoice>& EnclosurePanel::choices_of(std::optional<EnclosurePage> page) const
    {
        static const std::vector<EnclosureChoice> none;
        return page == EnclosurePage::Fences ? fences_ : page == EnclosurePage::Houses ? houses_ : page == EnclosurePage::Toys ? toys_ : none;
    }

    void EnclosurePanel::draw(DrawContext& context) const
    {
        DrawList& list = context.list;
        const info::CodedInfoPanel& c = style_.coded;
        const auto shifted = [](Rect r, f32 by) { return Rect { r.x0 + by, r.y0 + by, r.x1 + by, r.y1 + by }; };
        const auto plain = [&](Rect r, Corners corners, Color colour) {
            Shape s;
            s.rect = r;
            s.corners = corners;
            s.top = colour;
            s.bottom = colour;
            list.shape(&s);
        };

        const Rect d = disc();
        const f32 half = d.width() / 2;
        plain(shifted(d, info::info_panel::kShadowOffset), round_corners(half), c.shadow);
        if (page_)
        {
            const Rect s = strip();
            const Rect slab { s.x0, s.y0, s.x1 - c.strip_shadow, s.y1 - c.strip_shadow };
            const Corners top { c.corner, c.corner, 0, 0 };
            plain(shifted(slab, info::info_panel::kShadowOffset), top, c.shadow);
            plain(slab, top, c.body);
            plain({ slab.x0, slab.y0, slab.x1, slab.y0 + c.band_height }, top, c.band);
            // The choice picked is ringed, as in the game.
            if (picked_ && picked_->page == page_ && picked_->choice < choices_.size())
            {
                const Rect b = choices_[picked_->choice]->rect();
                Shape ring;
                ring.rect = { b.x0 - 2, b.y0 - 2, b.x1 + 2, b.y1 + 2 }; // Round the button's face, clear of it
                ring.corners = round_corners(ring.rect.width() / 2);
                ring.top = style_.chosen;
                ring.bottom = style_.chosen;
                ring.ring = 2;
                list.shape(&ring);
            }
        }

        // The disc: round on the left, flat on the right where it meets the strip.
        plain(d, page_ ? Corners { half, 0, 0, half } : round_corners(half), c.disc);
        if (page_)
            plain({ d.x0 + half, d.y0, d.x1, d.y0 + c.band_height }, { }, c.band);
        Shape rim;
        rim.rect = d;
        rim.corners = round_corners(half);
        rim.top = c.disc;
        rim.bottom = c.disc;
        rim.ring = c.rim;
        list.shape(&rim);
        const Rect back { d.x0 + c.rim, d.y0 + c.rim, d.x1 - c.rim, d.y1 - c.rim };
        plain(back, round_corners(back.width() / 2), c.view_back);
        if (picked_)
        {
            const std::vector<EnclosureChoice>& from = choices_of(picked_->page);
            if (picked_->choice < from.size())
            {
                const Point m = middle_of(d);
                const f32 h = enclosure_panel::kDiscIcon / 2;
                skin::draw_skin(&list, context.skins.find(from[picked_->choice].icon), { m.x - h, m.y - h, m.x + h, m.y + h });
            }
        }
    }

} // namespace rct3::ui::screens::build
