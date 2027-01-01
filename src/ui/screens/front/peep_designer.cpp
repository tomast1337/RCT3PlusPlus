// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/front/peep_designer.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/screens/tutorial/picker.hpp"
#include "ui/shape.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/window.hpp"

#include <format>
#include <utility>

namespace rct3::ui::screens::front
{

    namespace
    {

        namespace person = park::person;
        namespace fs = front_screen;
        namespace tm = tutorial::tutorial_picker;

        constexpr std::string_view kTitle = "AvatarEditor_Title";
        /// The square round the disc, which the layout part fills, in design units.
        constexpr Rect kDiscSquare { fs::kRingCentre.x - tm::kDiscRadius, fs::kRingCentre.y - tm::kDiscRadius, fs::kRingCentre.x + tm::kDiscRadius, fs::kRingCentre.y + tm::kDiscRadius };
        /// The shadow under the member: a flat disc across the bottom of the picture, as wide as this share of it
        /// and as tall as this share of its width. Chosen by eye.
        constexpr f32 kShadowWidth = 0.75f;
        constexpr f32 kShadowHeight = 0.5f;
        constexpr f32 kShadowSoftness = 10;
        constexpr f32 kPickedLine = 2; ///< Under the kind picked
        constexpr std::string_view kNewGroupMessage = "AvatarEditor_AddAvatarMessage";
        constexpr std::string_view kNewGroupName = "AvatarEditor_AddAvatarDefault";
        constexpr std::string_view kNewMemberMessage = "AvatarEditor_AddMemberMessage";
        constexpr std::string_view kNewMemberName = "AvatarEditor_AddMemberDefault";
        constexpr std::string_view kSaveMessage = "AvatarEditor_SaveAvatarMessage";
        constexpr std::string_view kDeleteGroupMessage = "AvatarEditor_DeleteAvatarMessage";
        constexpr std::string_view kDeleteMemberMessage = "AvatarEditor_DeleteMemberMessage";
        constexpr std::string_view kCrown = "AvatarEditor_CrownIcon";
        constexpr std::string_view kMakeLeaderIcon = "AvatarEditor_MakeCurrentLeaderIcon";
        constexpr std::string_view kIsLeaderIcon = "AvatarEditor_CurrentIsLeaderIcon";
        constexpr std::string_view kYes = "SMB_Label_Yes";
        constexpr std::string_view kNo = "SMB_Label_No";
        constexpr std::string_view kPromptName = "peep_name";
        constexpr std::string_view kQuestionName = "peep_question";
        constexpr std::array<std::string_view, person::kPersonKindCount> kKindIcons { "PersonEditor_ChildMaleIcon", "PersonEditor_ChildFemaleIcon", "PersonEditor_TeenageMaleIcon", "PersonEditor_TeenageFemaleIcon", "PersonEditor_AdultMaleIcon", "PersonEditor_AdultFemaleIcon" };
        constexpr std::array<std::string_view, person::kRideIntensities> kIntensities { "PersonEditor_Gentle", "PersonEditor_Normal", "PersonEditor_Wild", "PersonEditor_Crazy" };
        constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kLabels { {
            { "type_label", "PersonEditor_Type" },
            { "name_label", "PersonEditor_Name" },
            { "looks_label", "PersonEditor_Appearance" },
            { "swimsuit_label", "PersonEditor_ShowSwimSuit" },
            { "intensity_label", "PersonEditor_RideIntensity" },
        } };
        constexpr std::array<std::string_view, 3> kPartRows { "head", "body", "legs" };
        constexpr std::array<std::string_view, 3> kColourRows { "skin", "upper", "lower" };

        /// The widget called `name` in `held`, of class T, or the error saying the part needs one.
        template<typename T> std::expected<T*, std::string> needs(Widget* held, std::string_view part, std::string_view name, std::string_view kind)
        {
            auto* found = dynamic_cast<T*>(core::as_pointer(held->find(name)));
            if (found == nullptr)
                return std::unexpected(std::format("{} needs a {} named {}", part, kind, name));
            return found;
        }

    } // namespace

    std::expected<std::unique_ptr<Widget>, std::string> build_peep_designer(const InterfaceLayout* layout, const StringTable* strings)
    {
        const BuildContext context { .strings = strings };
        auto held = build_part(layout, kPeepDesignerPart, &context);
        if (!held)
            return held;
        Widget* h = held->get();
        if (h->placement.offsets.width() <= 0 || h->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kPeepDesignerPart));
        std::vector<std::string> buttons { "groups/new_group", "groups/delete_group", "groups/save_group", "groups/add_member", "groups/delete_member", "groups/edit_member", "groups/make_leader", "member/back", "member/random" };
        for (usize k = 0; k < person::kPersonKindCount; ++k)
            buttons.push_back(std::format("member/type{}", k));
        for (const auto rows : { kPartRows, kColourRows })
            for (const std::string_view row : rows)
                for (const std::string_view way : { "prev", "next" })
                    buttons.push_back(std::format("member/{}_{}", row, way));
        for (const std::string& b : buttons)
            if (auto found = needs<widgets::Button>(h, kPeepDesignerPart, b, "button"); !found)
                return std::unexpected(found.error());
        for (const auto& [label, _] : kLabels)
            if (auto found = needs<widgets::Label>(h, kPeepDesignerPart, std::format("member/{}", label), "label"); !found)
                return std::unexpected(found.error());
        for (const auto& check : {
                 needs<widgets::Dropdown>(h, kPeepDesignerPart, "groups/group", "dropdown").transform([](auto*) { return 0; }),
                 needs<widgets::ListBox>(h, kPeepDesignerPart, "groups/members", "list").transform([](auto*) { return 0; }),
                 needs<widgets::EditBox>(h, kPeepDesignerPart, "member/name", "text_input").transform([](auto*) { return 0; }),
                 needs<widgets::Tickbox>(h, kPeepDesignerPart, "member/swimsuit", "checkbox").transform([](auto*) { return 0; }),
                 needs<widgets::Dropdown>(h, kPeepDesignerPart, "member/intensity", "dropdown").transform([](auto*) { return 0; }),
                 needs<Widget>(h, kPeepDesignerPart, "member/preview", "spacer").transform([](auto*) { return 0; }),
             })
            if (!check)
                return std::unexpected(check.error());
        return held;
    }

    std::expected<std::unique_ptr<Widget>, std::string> build_peep_name(const InterfaceLayout* layout, const StringTable* strings)
    {
        const BuildContext context { .strings = strings };
        auto held = build_part(layout, kPeepNamePart, &context);
        if (!held)
            return held;
        Widget* h = held->get();
        if (h->placement.offsets.width() <= 0 || h->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kPeepNamePart));
        for (const auto& check : {
                 needs<widgets::Label>(h, kPeepNamePart, "message", "label").transform([](auto*) { return 0; }),
                 needs<widgets::EditBox>(h, kPeepNamePart, "name", "text_input").transform([](auto*) { return 0; }),
                 needs<widgets::Button>(h, kPeepNamePart, "ok", "button").transform([](auto*) { return 0; }),
                 needs<widgets::Button>(h, kPeepNamePart, "cancel", "button").transform([](auto*) { return 0; }),
             })
            if (!check)
                return std::unexpected(check.error());
        return held;
    }

    /// The box asking for a name: a line saying what for, the name, picked whole to type over, and a tick and a cross.
    class PeepDesigner::NamePrompt : public widgets::Window
    {
    public:
        NamePrompt(const widgets::WindowStyle* style, std::unique_ptr<Widget> held, std::u16string message, std::u16string name, Color text_colour)
            : widgets::Window(std::string(kPromptName), *style, held->placement.offsets.width() + style->content_inset.x0 + style->content_inset.x1, held->placement.offsets.height() + style->content_inset.y0 + style->content_inset.y1)
        {
            modal = true;
            Widget& body = content();
            while (!held->children().empty())
                body.adopt(held->remove(held->children().front().get()));
            auto& line = *core::as_pointer(body.find_as<widgets::Label>("message"));
            line.text = std::move(message);
            line.style.colour = text_colour;
            box_ = core::as_pointer(body.find_as<widgets::EditBox>("name"));
            box_->text = std::move(name);
            box_->select_all();
            ok_ = core::as_pointer(body.find_as<widgets::Button>("ok"));
            cancel_ = core::as_pointer(body.find_as<widgets::Button>("cancel"));
            default_button = ok_;
            cancel_button = cancel_;
        }

        [[nodiscard]] widgets::EditBox& box() const
        {
            return *box_;
        }

        /// Once answered: the name, or nothing when backed out of; the box closes with it.
        [[nodiscard]] std::optional<std::optional<std::u16string>> take_answer()
        {
            if (box_->take_commit() || ok_->take_click())
            {
                close();
                return std::optional<std::u16string>(box_->text);
            }
            if (cancel_->take_click() || close_button().take_click())
            {
                close();
                return std::optional<std::u16string> { };
            }
            return std::nullopt;
        }

        // The close button answers through take_answer().
        void update(const UpdateContext&) override
        {
        }

    private:
        widgets::EditBox* box_ = nullptr;
        widgets::Button* ok_ = nullptr;
        widgets::Button* cancel_ = nullptr;
    };

    PeepDesigner::PeepDesigner(std::string name, const PeepDesignerStyle* style, std::unique_ptr<Widget> held, const InterfaceLayout* layout, const StringTable* strings, random::Seed seed)
        : Widget(std::move(name))
        , style_(*style)
        , layout_(*layout)
        , strings_(*strings)
        , random_(random::seeded(seed))
    {
        placement = fill();
        content_ = &add<Widget>("content");
        content_->placement = top_left(0, 0, 0, 0); // Nowhere until the first layout
        Widget& body = *content_;
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        // The pages and what is on them, to place at the disc's scale.
        for (const auto& page : body.children())
        {
            placed_.push_back({ page.get(), page->placement.offsets });
            for (const auto& w : page->children())
                placed_.push_back({ w.get(), w->placement.offsets });
        }
        const auto button = [&](std::string_view path) { return core::as_pointer(body.find_as<widgets::Button>(path)); };
        groups_page_ = core::as_pointer(body.find("groups"));
        member_page_ = core::as_pointer(body.find("member"));
        for (const auto& [label, key] : kLabels)
        {
            auto& l = *core::as_pointer(body.find_as<widgets::Label>(std::format("member/{}", label)));
            l.text = text(key);
            l.style.colour = label == "swimsuit_label" ? style->text_colour : style->heading_colour;
        }
        group_list_ = core::as_pointer(body.find_as<widgets::Dropdown>("groups/group"));
        members_ = core::as_pointer(body.find_as<widgets::ListBox>("groups/members"));
        new_group_ = button("groups/new_group");
        delete_group_ = button("groups/delete_group");
        save_group_ = button("groups/save_group");
        add_member_ = button("groups/add_member");
        delete_member_ = button("groups/delete_member");
        edit_member_ = button("groups/edit_member");
        make_leader_ = button("groups/make_leader");
        back_ = button("member/back");
        random_button_ = button("member/random");
        for (usize k = 0; k < kinds_.size(); ++k)
            kinds_[k] = button(std::format("member/type{}", k));
        for (usize r = 0; r < 3; ++r)
        {
            parts_[r] = { button(std::format("member/{}_prev", kPartRows[r])), button(std::format("member/{}_next", kPartRows[r])) };
            colours_[r] = { button(std::format("member/{}_prev", kColourRows[r])), button(std::format("member/{}_next", kColourRows[r])) };
        }
        name_ = core::as_pointer(body.find_as<widgets::EditBox>("member/name"));
        swimsuit_ = core::as_pointer(body.find_as<widgets::Tickbox>("member/swimsuit"));
        intensity_ = core::as_pointer(body.find_as<widgets::Dropdown>("member/intensity"));
        for (const std::string_view key : kIntensities)
            intensity_->items.push_back(text(key));
        preview_area_ = core::as_pointer(body.find("member/preview"));
        member_page_->visible = false;
        show_groups();
    }

    std::u16string PeepDesigner::text(std::string_view key) const
    {
        return std::u16string(strings_.get(key));
    }

    person::GuestGroupFile* PeepDesigner::group()
    {
        if (!group_ || *group_ >= groups_.size())
            return nullptr;
        return &groups_[*group_].file;
    }

    void PeepDesigner::set_groups(std::vector<DesignerGroup> groups, person::GroupWardrobe wardrobe)
    {
        groups_ = std::move(groups);
        wardrobe_ = std::move(wardrobe);
        group_ = groups_.empty() ? std::nullopt : std::optional<usize>(0);
        member_.reset();
        member_page_->visible = false;
        groups_page_->visible = true;
        show_groups();
    }

    std::optional<const person::GroupMember&> PeepDesigner::edited_member() const
    {
        if (!member_page_->visible || !group_ || !member_ || *member_ >= groups_[*group_].file.members.size())
            return std::nullopt;
        return groups_[*group_].file.members[*member_];
    }

    std::optional<usize> PeepDesigner::take_save()
    {
        return std::exchange(save_out_, std::nullopt);
    }

    void PeepDesigner::saved(usize index, std::string file_name)
    {
        if (index >= groups_.size())
            return;
        groups_[index].file_name = std::move(file_name);
        groups_[index].game_file = false;
        show_groups();
    }

    std::optional<DesignerGroup> PeepDesigner::take_delete()
    {
        return std::exchange(delete_out_, std::nullopt);
    }

    Rect PeepDesigner::preview_rect() const
    {
        if (!member_page_->visible)
            return { };
        return preview_area_->rect();
    }

    void PeepDesigner::show_groups()
    {
        group_list_->items.clear();
        for (const DesignerGroup& g : groups_)
            group_list_->items.push_back(strings::to_utf16(g.file.name.value_or(g.file_name.substr(0, g.file_name.rfind('.')))));
        group_list_->select(group_);
        show_members(members_->selected());
    }

    void PeepDesigner::show_members(std::optional<usize> picked)
    {
        members_->items.clear();
        members_->icons.clear();
        members_->end_icons.clear();
        const person::GuestGroupFile* g = group();
        if (g != nullptr)
            for (usize m = 0; m < g->members.size(); ++m)
            {
                const auto kind = person::member_kind(&g->members[m]);
                members_->items.push_back(strings::to_utf16(g->members[m].name));
                members_->icons.push_back({ std::string(kKindIcons[static_cast<usize>(kind.value_or(person::PersonKind::AdultMale))]) });
                members_->end_icons.emplace_back(std::cmp_equal(g->leader, m) ? kCrown : std::string_view { });
            }
        if (picked && *picked >= members_->items.size())
            picked = members_->items.empty() ? std::nullopt : std::optional<usize>(members_->items.size() - 1);
        members_->select(picked);
    }

    void PeepDesigner::show_member()
    {
        const auto member = edited_member();
        if (!member)
            return;
        const auto kind = person::member_kind(&*member);
        for (usize k = 0; k < kinds_.size(); ++k)
            kinds_[k]->on = kind == static_cast<person::PersonKind>(k);
        name_->text = strings::to_utf16(member->name);
        intensity_->select(static_cast<usize>(std::clamp(member->ride_intensity, 0, person::kRideIntensities - 1)));
    }

    void PeepDesigner::ask_name(Asking asking, std::string_view message, std::string_view default_name)
    {
        auto held = build_peep_name(&layout_, &strings_);
        if (!held || parent() == nullptr)
            return;
        asking_ = asking;
        auto& prompt = parent()->add<NamePrompt>(&style_.question.window, std::move(*held), text(message), text(default_name), style_.text_colour);
        prompt.title = text(kTitle);
        prompt_ = &prompt;
    }

    void PeepDesigner::ask(Asking asking, std::u16string question)
    {
        if (parent() == nullptr)
            return;
        asking_ = asking;
        const std::vector<widgets::QuestionAnswer> answers { { text(kYes), style_.question.confirm_icon }, { text(kNo), style_.question.cancel_icon } };
        prompt_ = &parent()->add<widgets::QuestionBox>(std::string(kQuestionName), &style_.question, std::move(question), answers);
    }

    void PeepDesigner::answer(std::optional<std::u16string> name)
    {
        const Asking asked = std::exchange(asking_, Asking::Nothing);
        prompt_ = nullptr;
        if (!name)
            return;
        person::GuestGroupFile* g = group();
        switch (asked)
        {
            case Asking::NewGroup:
                // Saved for the first time, its count of saves becomes 0.
                groups_.push_back({ .file = { .version = -1, .name = strings::to_utf8(*name) } });
                group_ = groups_.size() - 1;
                members_->select(std::nullopt);
                show_groups();
                break;
            case Asking::NewMember:
                if (g != nullptr)
                {
                    person::add_group_member(g, person::make_member(strings::to_utf8(*name), person::PersonKind::ChildMale, &wardrobe_));
                    show_members(g->members.size() - 1);
                }
                break;
            case Asking::SaveGroup:
                save_out_ = group_;
                break;
            case Asking::DeleteGroup:
                if (group_ && *group_ < groups_.size())
                {
                    delete_out_ = std::move(groups_[*group_]);
                    groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(*group_));
                    group_ = groups_.empty() ? std::nullopt : std::optional<usize>(0);
                    members_->select(std::nullopt);
                    show_groups();
                }
                break;
            case Asking::DeleteMember:
                if (g != nullptr && members_->selected())
                {
                    person::remove_group_member(g, *members_->selected());
                    show_members(members_->selected());
                }
                break;
            case Asking::Nothing:
                break;
        }
    }

    void PeepDesigner::edit_member()
    {
        person::GuestGroupFile* g = group();
        if (g == nullptr || !member_ || *member_ >= g->members.size())
            return;
        person::GroupMember& m = g->members[*member_];
        for (usize k = 0; k < kinds_.size(); ++k)
            if (kinds_[k]->take_click())
                person::set_member_kind(&m, static_cast<person::PersonKind>(k), &wardrobe_);
        // With the swimsuit shown, the body and legs steps change the swimsuit's, and the colours its.
        const bool swim = swimsuit_->ticked;
        for (usize r = 0; r < 3; ++r)
            for (usize way = 0; way < 2; ++way)
            {
                const i32 step = way == 0 ? -1 : 1;
                if (parts_[r][way]->take_click())
                    person::step_member_part(&m, static_cast<person::GroupSection>(swim && r > 0 ? r + 2 : r), step, &wardrobe_);
                if (colours_[r][way]->take_click())
                    person::step_member_colour(&m, static_cast<person::GroupColour>(swim && r > 0 ? r + 2 : r), step);
            }
        if (random_button_->take_click())
            person::randomize_member(&m, &wardrobe_, &random_);
        if (name_->take_change())
            m.name = strings::to_utf8(name_->text);
        if (intensity_->take_change() && intensity_->selected())
            m.ride_intensity = static_cast<i32>(*intensity_->selected());
        show_member();
    }

    void PeepDesigner::update(const UpdateContext&)
    {
        // 0. Everything on the disc at its scale; the round buttons swell as the front screen's do.
        const auto disc_frame = fs::frame_for(rect(), style_.round);
        const tm::DiscPlace disc = tm::disc_place(&disc_frame);
        const Rect square = disc.rect(kDiscSquare);
        content_->placement = top_left(square.x0 - rect().x0, square.y0 - rect().y0, square.width(), square.height());
        for (const Placed& p : placed_)
        {
            p.widget->placement = top_left(p.design.x0 * disc.scale, p.design.y0 * disc.scale, p.design.width() * disc.scale, p.design.height() * disc.scale);
            if (auto* b = dynamic_cast<widgets::Button*>(p.widget); b != nullptr && b->skin == style_.button)
            {
                b->swell = { p.design.width() * disc.scale * (fs::kSwellFactor - 1) / 2 };
                b->swell_time = units::Seconds { (fs::kSwellFactor - 1) / fs::kSwellRate };
                b->icon_scale = disc.scale;
            }
        }

        // 1. A box asking: nothing else happens until it is answered.
        if (prompt_ != nullptr)
        {
            if (auto* name_box = dynamic_cast<NamePrompt*>(prompt_))
            {
                if (auto given = name_box->take_answer())
                    answer(std::move(*given));
            }
            else if (auto* question = dynamic_cast<widgets::QuestionBox*>(prompt_))
            {
                if (const auto given = question->take_answer())
                    answer(*given == 0 ? std::optional<std::u16string>(u"") : std::nullopt);
            }
            return;
        }

        // 2. The member face.
        if (member_page_->visible)
        {
            if (back_->take_click())
            {
                member_page_->visible = false;
                groups_page_->visible = true;
                show_members(member_);
                member_.reset();
                return;
            }
            edit_member();
            return;
        }

        // 3. The groups face.
        person::GuestGroupFile* g = group();
        if (group_list_->take_change())
        {
            group_ = group_list_->selected();
            show_members(std::nullopt);
            g = group();
        }
        const std::optional<usize> picked = members_->selected();
        const std::u16string group_name = group_ ? group_list_->items[*group_] : std::u16string { };
        if (new_group_->take_click())
            ask_name(Asking::NewGroup, kNewGroupMessage, kNewGroupName);
        else if (g != nullptr && save_group_->take_click())
            ask(Asking::SaveGroup, text(kSaveMessage) + u" '" + group_name + u"'");
        else if (g != nullptr && delete_group_->take_click())
        {
            std::u16string question = text(kDeleteGroupMessage);
            if (const auto at = question.find(u"%NAME%"); at != std::u16string::npos)
                question.replace(at, 6, group_name);
            ask(Asking::DeleteGroup, std::move(question));
        }
        else if (g != nullptr && add_member_->take_click())
            ask_name(Asking::NewMember, kNewMemberMessage, kNewMemberName);
        else if (g != nullptr && picked && delete_member_->take_click())
        {
            std::u16string question = text(kDeleteMemberMessage);
            if (const auto at = question.find(u"%NAME%"); at != std::u16string::npos)
                question.replace(at, 6, members_->items[*picked]);
            ask(Asking::DeleteMember, std::move(question));
        }
        else if (g != nullptr && picked && make_leader_->take_click())
        {
            g->leader = static_cast<i32>(*picked);
            show_members(picked);
        }
        else if (g != nullptr && picked && (edit_member_->take_click() || members_->take_activate()))
        {
            member_ = picked;
            swimsuit_->ticked = false;
            groups_page_->visible = false;
            member_page_->visible = true;
            show_member();
        }

        // 4. What can be pressed: a group from the game's folder is never deleted there; one without members has
        // nothing to save.
        const bool leads = g != nullptr && picked && std::cmp_equal(g->leader, *picked);
        delete_group_->enabled = g != nullptr && !groups_[*group_].game_file;
        save_group_->enabled = g != nullptr && !g->members.empty();
        add_member_->enabled = g != nullptr;
        delete_member_->enabled = picked.has_value();
        edit_member_->enabled = picked.has_value();
        make_leader_->enabled = picked.has_value() && !leads;
        make_leader_->icon = leads ? kIsLeaderIcon : kMakeLeaderIcon;
    }

    void PeepDesigner::draw(DrawContext& context) const
    {
        const auto disc_frame = fs::frame_for(rect(), style_.round);
        const tm::DiscPlace disc = tm::disc_place(&disc_frame);
        tm::draw_disc(&context, &style_.quarters, &disc);
        if (!member_page_->visible)
            return;
        for (const widgets::Button* kind : kinds_)
        {
            if (kind->on)
            {
                const Rect r = kind->rect();
                context.list.fill({ r.x0, r.y1, r.x1, r.y1 + kPickedLine * disc.scale }, style_.heading_colour);
            }
        }
        const Rect at = preview_area_->rect();
        const f32 w = at.width() * kShadowWidth;
        const f32 h = w * kShadowHeight;
        const f32 cx = (at.x0 + at.x1) / 2;
        const Shape shadow { .rect = { cx - w / 2, at.y1 - h, cx + w / 2, at.y1 }, .corners = round_corners(h / 2), .top = style_.shadow, .bottom = style_.shadow, .softness = kShadowSoftness * disc.scale };
        context.list.shape(&shadow);
        if (preview_ != 0)
            context.list.image(at, preview_, { 0, 0, 1, 1 });
    }

} // namespace rct3::ui::screens::front
