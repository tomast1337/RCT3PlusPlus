// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/career/picker.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/skin/library.hpp"
#include "ui/widgets/panel.hpp"

#include <cstdint>
#include <cstdio>
#include <format>

namespace rct3::ui::screens::career
{

    namespace
    {

        constexpr std::string_view kTitle = "ProfileWindow_Title";
        constexpr std::string_view kSubtitle = "ProfileWindow_SubTitle";
        constexpr std::string_view kLoadLabel = "ProfileWindow_Load_TT";
        constexpr std::string_view kNewLabel = "ProfileWindow_New_TT";
        constexpr std::string_view kDeleteLabel = "ProfileWindow_Delete_TT";
        constexpr std::string_view kCancelLabel = "ProfileWindow_Cancel_TT";
        constexpr std::string_view kConfirmDelete = "ProfileWindow_ConfirmDeleteMessage";
        constexpr std::string_view kYes = "SMB_Label_Yes";
        constexpr std::string_view kNo = "SMB_Label_No";
        constexpr std::string_view kQuestionName = "career_question";

        std::u16string number(usize n)
        {
            return strings::to_utf16(std::to_string(n));
        }

    } // namespace

    std::u16string career_percent(f32 percent)
    {
        std::array<char, 32> text { };
        std::snprintf(text.data(), text.size(), "%.3g%%", static_cast<f64>(percent));
        return strings::to_utf16(text.data());
    }

    /// One career: the hats and their counts, the picture, the name and the progress.
    class CareerDialog::Row : public Widget
    {
    public:
        Row(std::string name, const CareerDialogStyle* style)
            : Widget(std::move(name))
            , style_(*style)
        {
            const f32 c = style->cell;
            for (usize i = 0; i < counts.size(); ++i)
            {
                widgets::Label& l = add<widgets::Label>(std::format("count{}", i), std::u16string { }, style->font);
                l.style.colour = style->text_colour;
                l.style.vertical = Align::Centre;
                l.placement = top_left(c, c * static_cast<f32>(i), c, c);
                counts[i] = &l;
            }
            const f32 text_width = style->row_width - style->text_x;
            box = &add<widgets::EditBox>("name");
            box->skin = { };
            box->focused_skin = style->name_box_focused;
            box->font = style->font;
            box->max_length = style->name_length;
            box->padding.y0 = 0;
            box->padding.y1 = 0;
            box->placement = top_left(style->text_x, 0, text_width, c);
            progress = &add<widgets::Label>("progress", std::u16string { }, style->font);
            progress->style.colour = style->text_colour;
            progress->style.vertical = Align::Centre;
            progress->placement = top_left(style->text_x + box->padding.x0, 2 * c, text_width, c);
        }

        std::array<widgets::Label*, 3> counts { };
        widgets::EditBox* box = nullptr;
        widgets::Label* progress = nullptr;
        std::u16string known_name; // As the owner last gave it
        TextureId picture = 0;
        usize position = 0;
        bool selected = false;

        void set(CareerRow career)
        {
            known_name = career.name;
            box->text = std::move(career.name);
            picture = career.picture;
            counts[0]->text = number(career.score.tycoon);
            counts[1]->text = number(career.score.entrepreneur);
            counts[2]->text = number(career.score.completed);
            progress->text = career_percent(career.score.percent);
        }

        [[nodiscard]] bool take_click()
        {
            return std::exchange(clicks_, 0) > 0;
        }
        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        void on_release(Point, bool inside) override
        {
            if (inside)
                ++clicks_;
        }

        void draw(DrawContext& context) const override
        {
            const Rect& r = rect();
            context.list.fill(r, style_.row_colours[position % 2]);
            const f32 c = style_.cell;
            for (usize i = 0; i < style_.hats.size(); ++i)
            {
                const f32 y = r.y0 + c * static_cast<f32>(i);
                skin::draw_skin(&context.list, context.skins.find(style_.hats[i]), { r.x0, y, r.x0 + c, y + c });
            }
            const Rect& p = style_.picture;
            const Rect at { r.x0 + p.x0, r.y0 + p.y0, r.x0 + p.x1, r.y0 + p.y1 };
            if (picture != 0)
                context.list.image(at, picture, { 0, 0, 1, 1 });
            else
                skin::draw_skin(&context.list, context.skins.find(style_.no_picture), at);
            skin::draw_skin(&context.list, context.skins.find(selected ? style_.row_frame_selected : style_.row_frame), r);
        }

    private:
        const CareerDialogStyle& style_;
        i32 clicks_ = 0;
    };

    std::expected<std::unique_ptr<Widget>, std::string> build_career_dialog(const InterfaceLayout* layout, const StringTable* strings)
    {
        const BuildContext context { .strings = strings };
        auto held = build_part(layout, kCareerPickerPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kCareerPickerPart));
        for (const std::string_view label : { "subtitle", "hover" })
        {
            if (!(*held)->find(label) || dynamic_cast<const widgets::Label*>(&*(*held)->find(label)) == nullptr)
                return std::unexpected(std::format("{} needs a label named {}", kCareerPickerPart, label));
        }
        for (const std::string_view button : { "new", "load", "cancel", "delete" })
        {
            if (!(*held)->find(button) || dynamic_cast<const widgets::Button*>(&*(*held)->find(button)) == nullptr)
                return std::unexpected(std::format("{} needs a button named {}", kCareerPickerPart, button));
        }
        widgets::ScrollArea* list = nullptr;
        if (const auto found = (*held)->find("list"))
            list = dynamic_cast<widgets::ScrollArea*>(&*found);
        if (list == nullptr || !list->vertical() || list->horizontal())
            return std::unexpected(std::format("{} needs a scroll named list, with a bar down", kCareerPickerPart));
        return held;
    }

    CareerDialog::CareerDialog(std::string name, const CareerDialogStyle* style, std::unique_ptr<Widget> held, const StringTable* strings)
        : widgets::Window(std::move(name), style->window, held->placement.offsets.width() + style->window.content_inset.x0 + style->window.content_inset.x1, held->placement.offsets.height() + style->window.content_inset.y0 + style->window.content_inset.y1)
        , style_(*style)
        , strings_(*strings)
    {
        title = text(kTitle);
        icon = style->icon;
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));

        auto& subtitle = *core::as_pointer(body.find_as<widgets::Label>("subtitle"));
        subtitle.text = text(kSubtitle);
        subtitle.style.colour = style->text_colour;
        list_ = core::as_pointer(body.find_as<widgets::ScrollArea>("list"));
        hover_ = core::as_pointer(body.find_as<widgets::Label>("hover"));
        hover_->style.colour = style->hover_colour;
        new_ = core::as_pointer(body.find_as<widgets::Button>("new"));
        load_ = core::as_pointer(body.find_as<widgets::Button>("load"));
        cancel_ = core::as_pointer(body.find_as<widgets::Button>("cancel"));
        delete_ = core::as_pointer(body.find_as<widgets::Button>("delete"));
        cancel_button = cancel_;
    }

    std::u16string CareerDialog::text(std::string_view key) const
    {
        return std::u16string(strings_.get(key));
    }

    CareerDialog::Row& CareerDialog::make_row(usize index, CareerRow career)
    {
        Row& row = list_->content().add<Row>(std::format("row{}", made_++), &style_);
        row.position = index;
        row.set(std::move(career));
        return row;
    }

    void CareerDialog::place_rows()
    {
        for (usize i = 0; i < rows_.size(); ++i)
        {
            rows_[i]->position = i;
            rows_[i]->placement = top_left(0, static_cast<f32>(i) * style_.row_height, style_.row_width, style_.row_height);
        }
    }

    void CareerDialog::set_careers(std::vector<CareerRow> careers)
    {
        for (const Row* row : rows_)
            list_->content().remove(row);
        rows_.clear();
        for (usize i = 0; i < careers.size(); ++i)
            rows_.push_back(&make_row(i, std::move(careers[i])));
        place_rows();
        last_clicked_.reset();
        select(rows_.empty() ? std::nullopt : std::optional<usize>(0));
    }

    void CareerDialog::set_career(usize index, CareerRow career)
    {
        if (index < rows_.size())
            rows_[index]->set(std::move(career));
    }

    void CareerDialog::add_career(CareerRow career)
    {
        rows_.push_back(&make_row(rows_.size(), std::move(career)));
        place_rows();
        select(rows_.size() - 1);
    }

    void CareerDialog::select(std::optional<usize> index)
    {
        if (index && *index >= rows_.size())
            index.reset();
        selected_ = index;
        for (usize i = 0; i < rows_.size(); ++i)
            rows_[i]->selected = index == i;
    }

    widgets::EditBox& CareerDialog::name_box(usize index) const
    {
        return *rows_.at(index)->box;
    }

    std::array<std::u16string, 4> CareerDialog::row_text(usize index) const
    {
        const Row& row = *rows_.at(index);
        return { row.counts[0]->text, row.counts[1]->text, row.counts[2]->text, row.progress->text };
    }

    void CareerDialog::click_row(usize index)
    {
        if (index < rows_.size())
            rows_[index]->on_release({ }, true);
    }

    std::optional<usize> CareerDialog::take_load()
    {
        return std::exchange(load_out_, std::nullopt);
    }

    bool CareerDialog::take_new()
    {
        return std::exchange(new_out_, false);
    }

    std::optional<usize> CareerDialog::take_delete()
    {
        return std::exchange(delete_out_, std::nullopt);
    }

    std::optional<CareerDialog::Rename> CareerDialog::take_rename()
    {
        return std::exchange(rename_out_, std::nullopt);
    }

    void CareerDialog::check_rename(usize index)
    {
        Row& row = *rows_[index];
        if (row.box->text == row.known_name)
            return;
        if (row.box->text.empty())
        {
            row.box->text = row.known_name; // A career keeps a name
            return;
        }
        row.known_name = row.box->text;
        rename_out_ = Rename { index, row.box->text };
    }

    void CareerDialog::load()
    {
        if (!selected_)
            return;
        check_rename(*selected_);
        load_out_ = selected_;
    }

    void CareerDialog::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        since_click_ += context.elapsed;

        if (question_ != nullptr)
        {
            if (const auto given = question_->take_answer())
            {
                question_ = nullptr; // It closes with the answer
                if (*given == 0 && deleting_ && *deleting_ < rows_.size())
                {
                    const usize index = *deleting_;
                    list_->content().remove(rows_[index]);
                    rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(index));
                    place_rows();
                    select(std::nullopt);
                    last_clicked_.reset();
                    delete_out_ = index;
                }
                deleting_.reset();
            }
            return;
        }

        for (usize i = 0; i < rows_.size(); ++i)
        {
            if (rows_[i]->box->take_commit())
                check_rename(i);
            if (!rows_[i]->take_click())
                continue;
            const bool twice = last_clicked_ == i && since_click_ <= style_.double_click;
            select(i);
            last_clicked_ = i;
            since_click_ = { };
            if (twice)
                load();
        }

        if (new_->take_click())
            new_out_ = true;
        if (load_->take_click())
            load();
        if (cancel_->take_click())
            close();
        if (delete_->take_click() && selected_ && parent())
        {
            deleting_ = selected_;
            const std::vector<widgets::QuestionAnswer> answers { { text(kYes), style_.question.confirm_icon }, { text(kNo), style_.question.cancel_icon } };
            question_ = &parent()->add<widgets::QuestionBox>(std::string(kQuestionName), &style_.question, text(kConfirmDelete), answers);
        }

        hover_->text.clear();
        if (new_->hovered())
            hover_->text = text(kNewLabel);
        else if (load_->hovered())
            hover_->text = text(kLoadLabel);
        else if (cancel_->hovered())
            hover_->text = text(kCancelLabel);
        else if (delete_->hovered())
            hover_->text = text(kDeleteLabel);
    }

} // namespace rct3::ui::screens::career
