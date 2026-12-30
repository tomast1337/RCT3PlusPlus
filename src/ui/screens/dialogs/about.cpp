// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/dialogs/about.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <ranges>
#include <utility>

namespace rct3::ui::screens::dialogs
{

    namespace
    {

        constexpr std::string_view kTitle = "ProgramInfoDialog_Title";
        /// What the layout's part calls each page's tab and the page itself, in the order of AboutPage.
        constexpr std::array<std::string_view, kAboutPageCount> kTabNames = { "File_AboutRCT", "File_Credits_Stars" };
        constexpr std::array<std::string_view, kAboutPageCount> kPageNames = { "ProgramInfoDialog_ProgramInfoTabHelp", "ProgramInfoDialog_CreditsPanelTabHelp" };
        constexpr std::string_view kGameName = "ProgramInfo_Title";
        constexpr std::string_view kCopyright = "ProgramInfo_Copyright";                  ///< + 1, 2, ...
        constexpr std::string_view kBaseName = "RCT3_Name";                               ///< Over the base game's credits
        constexpr std::string_view kBaseCredits = "ProgramInfoDialog_GeneralCredits";     ///< + 0, 1, ...
        constexpr std::string_view kPackCredits = "ProgramInfoDialog_GeneralCredits_AOP"; ///< + pack, '_', 0, 1, ...
        /// The add-on packs' names, by number.
        constexpr std::array<std::string_view, 2> kPackNames = { "ContentPackName_SoakedAddOn", "ContentPackName_WildAddOn" };

        /// The credits under one key prefix, numbered from 0 until one is missing.
        void add_credits(std::vector<CreditLine>* out, const StringTable* strings, std::u16string heading, std::string_view prefix, random::RandomState* random, i32* gaps, i32* row)
        {
            if (!strings->contains(std::format("{}0", prefix)))
                return;
            ++*gaps;
            out->push_back({ std::move(heading), CreditLine::Kind::Heading, Align::Centre, 0, *gaps, (*row)++ });
            for (i32 k = 0;; ++k)
            {
                const std::string key = std::string(prefix) + std::to_string(k);
                if (!strings->contains(key))
                    break;
                ++*gaps;
                // Alternately from the right and the left edge, moved in by a random amount.
                const Align align = k % 2 == 0 ? Align::End : Align::Start;
                const auto inset = static_cast<f32>(random::unit(random));
                bool first = true;
                for (const auto part : std::views::split(strings->get(key), u'|'))
                {
                    std::u16string text(part.begin(), part.end());
                    out->push_back({ std::move(text), first ? CreditLine::Kind::Role : CreditLine::Kind::Name, align, inset, *gaps, (*row)++ });
                    first = false;
                }
            }
        }

        /// Copies `prefix` + first, + first + 1, ... from `from` until one is missing.
        void copy_numbered(StringTable* to, const StringTable* from, std::string_view prefix, i32 first)
        {
            for (i32 k = first; from->contains(std::string(prefix) + std::to_string(k)); ++k)
                to->add(std::string(prefix) + std::to_string(k), std::u16string(from->get(std::string(prefix) + std::to_string(k))));
        }

    } // namespace

    void add_game_credits(StringTable* to, const StringTable* game)
    {
        copy_numbered(to, game, kCopyright, 1);
        copy_numbered(to, game, kBaseCredits, 0);
        for (usize pack = 0; pack < kPackNames.size(); ++pack)
            copy_numbered(to, game, std::format("{}{}_", kPackCredits, pack), 0);
    }

    std::vector<std::u16string> about_info_lines(const StringTable* strings)
    {
        std::vector<std::u16string> lines { std::u16string(strings->get(kGameName)) };
        for (i32 n = 1;; ++n)
        {
            const std::string key = std::string(kCopyright) + std::to_string(n);
            if (!strings->contains(key))
                break;
            lines.emplace_back(strings->get(key));
        }
        return lines;
    }

    std::vector<CreditLine> credit_lines(const StringTable* strings, std::span<const i32> packs, random::RandomState* random)
    {
        auto newest_first = packs | std::ranges::to<std::vector<i32>>();
        std::ranges::sort(newest_first, std::greater { });
        std::vector<CreditLine> out;
        i32 gaps = 0;
        i32 row = 0;
        for (const i32 pack : newest_first)
        {
            if (pack < 0 || static_cast<usize>(pack) >= kPackNames.size())
                continue;
            const std::string prefix = std::format("{}{}_", kPackCredits, pack);
            add_credits(&out, strings, std::u16string(strings->get(kPackNames.at(static_cast<usize>(pack)))), prefix, random, &gaps, &row);
        }
        add_credits(&out, strings, std::u16string(strings->get(kBaseName)), kBaseCredits, random, &gaps, &row);
        return out;
    }

    CreditsScroller::CreditsScroller(std::string name, std::vector<CreditLine> lines, const AboutWindowStyle* style)
        : Widget(std::move(name))
        , lines_(std::move(lines))
        , style_(*style)
    {
        clip_children = true;
    }

    f32 CreditsScroller::line_y(const CreditLine* line, f32 line_height) const
    {
        // No gap above the first credit: the roll starts with it at the top.
        return static_cast<f32>(std::max(0, line->gaps - 1)) * style_.credit_gap + static_cast<f32>(line->row) * line_height;
    }

    void CreditsScroller::update(const UpdateContext& context)
    {
        const auto f = context.fonts ? context.fonts->get(style_.font) : std::nullopt;
        if (f && !lines_.empty())
            length_ = line_y(&lines_.back(), f->line_height()) + f->line_height();

        // Up until the last line is in sight at the bottom, then from the top again.
        const f32 end = length_ - rect().height();
        if (end <= 0)
        {
            offset_ = 0;
            return;
        }
        offset_ += context.elapsed.value * style_.roll_speed.value * (pressed() ? style_.fast_factor : 1.0f);
        if (offset_ > end)
            offset_ = 0;
    }

    void CreditsScroller::draw(DrawContext& context) const
    {
        const auto f = context.fonts.get(style_.font);
        if (!f)
            return;
        if (!context.list.push_clip(rect()))
        {
            context.list.pop_clip();
            return;
        }
        const Rect& r = rect();
        const f32 w = r.width();
        const f32 top = std::round(r.y0 - offset_);
        for (const CreditLine& line : lines_)
        {
            const f32 y = top + line_y(&line, f->line_height());
            if (y + f->line_height() < r.y0)
                continue;
            if (y > r.y1)
                break;
            Rect box { r.x0, y, r.x1, y + f->line_height() };
            const f32 in = std::round(line.inset * style_.most_inset * w);
            if (line.align == Align::Start)
                box.x0 += in;
            else if (line.align == Align::End)
                box.x1 -= in;
            const Color colour = line.kind == CreditLine::Kind::Name ? style_.text_colour : style_.role_colour;
            draw_text(&context.list, &*f, line.text, box, { colour, line.align, Align::Start, false });
        }
        context.list.pop_clip();
    }

    std::expected<std::unique_ptr<Widget>, std::string> build_about_window(const InterfaceLayout* layout, const Palette* palette, const StringTable* strings)
    {
        const BuildContext context { .palette = palette, .strings = strings };
        auto held = build_part(layout, kAboutPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kAboutPart));
        if (!(*held)->find("caption") || dynamic_cast<const widgets::Label*>(&*(*held)->find("caption")) == nullptr)
            return std::unexpected(std::format("{} needs a label named caption", kAboutPart));
        for (usize i = 0; i < kAboutPageCount; ++i)
        {
            if (!(*held)->find(kTabNames[i]) || dynamic_cast<const widgets::Button*>(&*(*held)->find(kTabNames[i])) == nullptr)
                return std::unexpected(std::format("{} needs a button named {}", kAboutPart, kTabNames[i]));
            if (!(*held)->find(kPageNames[i]))
                return std::unexpected(std::format("{} needs a page named {}", kAboutPart, kPageNames[i]));
        }
        return held;
    }

    GameInfoBox::GameInfoBox(std::string name, const AboutWindowStyle* style, std::unique_ptr<Widget> held, const StringTable* strings, const AddOnPacks* packs, random::Seed seed)
        : widgets::Window(std::move(name), style->window, held->placement.offsets.width() + style->window.content_inset.x0 + style->window.content_inset.x1, held->placement.offsets.height() + style->window.content_inset.y0 + style->window.content_inset.y1)
        , style_(*style)
    {
        title = strings->get(kTitle);
        icon = style->icon;
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));

        caption_ = core::as_pointer(body.find_as<widgets::Label>("caption"));
        for (usize i = 0; i < kAboutPageCount; ++i)
        {
            tabs_.at(i) = core::as_pointer(body.find_as<widgets::Button>(kTabNames[i]));
            captions_.at(i) = tabs_.at(i)->tooltip;
            pages_.at(i) = core::as_pointer(body.find(kPageNames[i]));
            page_home_.at(i) = pages_.at(i)->placement.offsets;
        }

        Widget& info = *pages_.at(static_cast<usize>(AboutPage::Info));
        const std::vector<std::u16string> lines = about_info_lines(strings);
        for (usize i = 0; i < lines.size(); ++i)
        {
            auto& label = info.add<widgets::Label>(std::format("line{}", i), lines[i], i == 0 ? style->title_font : style->font);
            label.style.colour = style->text_colour;
            label.style.wrap = true;
            info_.push_back(&label);
        }
        place_info();

        random::RandomState random = random::seeded(seed);
        credits_ = &pages_.at(static_cast<usize>(AboutPage::Credits))->add<CreditsScroller>("roll", credit_lines(strings, *packs, &random), style);
        credits_->placement = fill();
        show_page(AboutPage::Info);
    }

    void GameInfoBox::place_info()
    {
        // Each line under the one before, as tall as it wraps to.
        f32 y = 0;
        for (widgets::Label* label : info_)
        {
            const f32 height = std::max(1.0f, label->extent().height());
            label->placement = top_left(0, y, page_home_.at(static_cast<usize>(AboutPage::Info)).width(), height);
            y += height + style_.line_gap;
        }
        info_height_ = std::max(0.0f, y - style_.line_gap);
    }

    void GameInfoBox::fit_page()
    {
        // The info page as tall as its lines, as the game sizes it to them; the credits at their own height.
        const Rect home = page_home_.at(static_cast<usize>(page_));
        f32 page = home.height();
        if (page_ == AboutPage::Info && info_height_ > 0)
            page = info_height_;
        const Rect& in = style_.window.content_inset;
        set_height(in.y0 + home.y0 + page + in.y1);
        pages_.at(static_cast<usize>(page_))->placement = top_left(home.x0, home.y0, home.width(), page);
    }

    void GameInfoBox::show_page(AboutPage page)
    {
        if (page == AboutPage::Credits && page_ != AboutPage::Credits)
            credits_->restart();
        page_ = page;
        for (usize i = 0; i < kAboutPageCount; ++i)
        {
            const bool current = i == static_cast<usize>(page);
            pages_.at(i)->visible = current;
            tabs_.at(i)->on = current;
        }
        caption_->text = captions_.at(static_cast<usize>(page));
    }

    void GameInfoBox::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        for (usize i = 0; i < kAboutPageCount; ++i)
        {
            if (tabs_.at(i)->take_click())
                show_page(static_cast<AboutPage>(i));
        }
        show_page(page_); // A click on the open tab would have turned it off
        place_info();
        fit_page();
    }

} // namespace rct3::ui::screens::dialogs
