// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/dialogs/files.hpp"

#include "core/types.hpp"
#include "ui/save_text.hpp"
#include "ui/skin/library.hpp"
#include "ui/widgets/panel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>

namespace rct3::ui::screens::dialogs
{

    namespace
    {

        constexpr std::string_view kLoadTitle = "LGD_Title";
        constexpr std::string_view kSaveTitle = "SGD_Title";
        constexpr std::string_view kOpenLabel = "FD_Label_Open";
        constexpr std::string_view kSaveLabel = "FD_Label_Save";
        constexpr std::string_view kCancelLabel = "FD_Label_Cancel";
        constexpr std::string_view kDeleteLabel = "FD_Label_Delete";
        constexpr std::string_view kNameTip = "FD_TT_FileName";
        constexpr std::string_view kListTip = "FD_TT_FileList";
        constexpr std::string_view kScanning = "FD_Scanning"; ///< Two "%d": the file being read and how many
        constexpr std::string_view kScanComplete = "FD_ScanComplete";
        constexpr std::string_view kNoFiles = "FD_NoFiles";
        constexpr std::string_view kDeleteFile = "FD_DeleteFile"; ///< With %FILENAME%
        constexpr std::string_view kRenameFile = "FD_RenameFile"; ///< With %OLDNAME% and %NEWNAME%
        constexpr std::string_view kRenameFailed = "FD_RenameFailed";
        constexpr std::string_view kReplace = "SGD_Save"; ///< With %FILENAME%
        constexpr std::string_view kNeedName = "SGD_NeedAName";
        constexpr std::string_view kNoDot = "SGD_NameCannotStartWithDot";
        constexpr std::string_view kNoSpace = "SGD_NameCannotStartWithSpace";
        constexpr std::string_view kYes = "SMB_Label_Yes";
        constexpr std::string_view kNo = "SMB_Label_No";
        constexpr std::string_view kOk = "SMB_Label_OK";
        constexpr std::u16string_view kUnread = u"<Scanning...>"; ///< A row's first line until its file is read
        constexpr std::u16string_view kExtension = u".park";      ///< Ours, which saving writes
        constexpr std::u16string_view kOriginal = u".dat";        ///< The original game's, only ever read
        constexpr std::u16string_view kDesign = u".trk";          ///< A ride's design, in the game's format
        /// What file names may hold besides letters and digits, as in the game.
        constexpr std::u16string_view kNameCharacters = u" _.,'!()[]-+=#;";
        constexpr std::string_view kQuestionName = "file_question";

        std::u16string name_characters()
        {
            std::u16string out;
            for (char16_t c = u'a'; c <= u'z'; ++c)
                out += c;
            for (char16_t c = u'A'; c <= u'Z'; ++c)
                out += c;
            for (char16_t c = u'0'; c <= u'9'; ++c)
                out += c;
            return out + std::u16string(kNameCharacters);
        }

        char16_t lower(char16_t c)
        {
            return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c - u'A' + u'a') : c;
        }

        bool same_name(std::u16string_view a, std::u16string_view b)
        {
            return std::ranges::equal(a, b, [](char16_t x, char16_t y) { return lower(x) == lower(y); });
        }

        /// How long the save extension `name` ends with is, ours or the game's; 0 for none.
        usize extension_size(std::u16string_view name)
        {
            for (const std::u16string_view e : { kExtension, kOriginal, kDesign })
            {
                if (name.size() >= e.size() && same_name(name.substr(name.size() - e.size()), e))
                    return e.size();
            }
            return 0;
        }

        std::u16string replaced(std::u16string text, std::u16string_view key, std::u16string_view value)
        {
            const usize at = text.find(key);
            if (at != std::u16string::npos)
                text.replace(at, key.size(), value);
            return text;
        }

        std::u16string number(usize n)
        {
            const std::string s = std::to_string(n);
            return std::u16string(s.begin(), s.end());
        }

        Color mix(Color a, Color b, f32 t)
        {
            const auto m = [t](u8 x, u8 y) { return static_cast<u8>(std::lround(static_cast<f32>(x) + (static_cast<f32>(y) - static_cast<f32>(x)) * t)); };
            return { m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a) };
        }

    } // namespace

    std::u16string shown_file_name(std::u16string_view file)
    {
        return std::u16string(file.substr(0, file.size() - extension_size(file)));
    }

    std::u16string with_save_extension(std::u16string_view name, std::u16string_view extension)
    {
        return shown_file_name(name) + std::u16string(extension.empty() ? kExtension : extension);
    }

    /// One file: its picture, its name to rename it by, and three lines about it.
    class FileDialog::Row : public Widget
    {
    public:
        Row(std::string name, const FileDialogStyle* style, std::u16string shown)
            : Widget(std::move(name))
            , style_(*style)
        {
            box = &add<widgets::EditBox>("name", std::move(shown));
            box->skin = { };
            box->focused_skin = style->name_box_focused;
            box->font = style->font;
            box->max_length = style->rename_length;
            box->padding.y0 = 0; // The box is only as tall as the text
            box->padding.y1 = 0;
            box->allowed = name_characters();
            box->placement = top_left(style->name_box_rect.x0, style->name_box_rect.y0, style->name_box_rect.width(), style->name_box_rect.height());
            for (usize i = 0; i < lines.size(); ++i)
            {
                widgets::Label& l = add<widgets::Label>(std::format("line{}", i), std::u16string { }, style->font);
                l.style.colour = style->line_colour;
                l.style.vertical = Align::Centre;
                l.placement = top_left(style->lines_x, style->lines_top + static_cast<f32>(i) * (style->line_height - 4), style->lines_width, style->line_height - 4);
                labels[i] = &l;
            }
            set_lines({ std::u16string(kUnread), { }, { } });
        }

        widgets::EditBox* box = nullptr;
        std::array<widgets::Label*, 3> labels { };
        std::array<std::u16string, 3> lines;
        TextureId picture = 0;
        bool selected = false;

        void set_lines(std::array<std::u16string, 3> text)
        {
            lines = std::move(text);
            for (usize i = 0; i < lines.size(); ++i)
                labels[i]->text = lines[i];
        }

        [[nodiscard]] bool take_click()
        {
            return std::exchange(clicks_, 0) > 0;
        }

        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        /// A hand over the row, which picks the file.
        [[nodiscard]] CursorKind cursor(Point) const override
        {
            return CursorKind::Hand;
        }
        void on_release(Point, bool inside) override
        {
            if (inside)
                ++clicks_;
        }

        void draw(DrawContext& context) const override
        {
            const Rect& r = rect();
            if (selected)
                context.list.fill(r, style_.selected_colour);
            const Rect& p = style_.picture;
            const Rect frame { r.x0 + p.x0, r.y0 + p.y0, r.x0 + p.x1, r.y0 + p.y1 };
            skin::draw_skin(&context.list, context.skins.find(style_.border), frame);
            if (picture != 0)
            {
                const f32 i = style_.picture_inset;
                context.list.image({ frame.x0 + i, frame.y0 + i, frame.x1 - i, frame.y1 - i }, picture, { 0, 0, 1, 1 });
            }
        }

    private:
        const FileDialogStyle& style_;
        i32 clicks_ = 0;
    };

    std::expected<std::unique_ptr<Widget>, std::string> build_file_dialog(const InterfaceLayout* layout, FileDialogMode mode, const StringTable* strings)
    {
        std::string_view part = kLoadFilePart;
        if (mode == FileDialogMode::Save)
            part = kSaveFilePart;
        const BuildContext context { .strings = strings };
        auto held = build_part(layout, part, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", part));
        for (const std::string_view button : { "open", "cancel", "delete" })
        {
            if (!(*held)->find(button) || dynamic_cast<const widgets::Button*>(&*(*held)->find(button)) == nullptr)
                return std::unexpected(std::format("{} needs a button named {}", part, button));
        }
        for (const std::string_view label : { "hover", "status" })
        {
            if (!(*held)->find(label) || dynamic_cast<const widgets::Label*>(&*(*held)->find(label)) == nullptr)
                return std::unexpected(std::format("{} needs a label named {}", part, label));
        }
        if (!(*held)->find("list"))
            return std::unexpected(std::format("{} needs room named list", part));
        if (mode == FileDialogMode::Save && !(*held)->find("file_name"))
            return std::unexpected(std::format("{} needs room named file_name", part));
        return held;
    }

    FileDialog::FileDialog(std::string name, const FileDialogStyle* style, std::unique_ptr<Widget> held, const StringTable* strings, FileDialogMode mode, bool twelve_hour)
        : widgets::Window(std::move(name), style->window, held->placement.offsets.width() + style->window.content_inset.x0 + style->window.content_inset.x1, held->placement.offsets.height() + style->window.content_inset.y0 + style->window.content_inset.y1)
        , style_(*style)
        , strings_(*strings)
        , mode_(mode)
        , twelve_hour_(twelve_hour)
    {
        const bool saving = mode == FileDialogMode::Save;
        const Rect& in = style->window.content_inset;
        placement = centred(held->placement.offsets.width() + in.x0 + in.x1, held->placement.offsets.height() + in.y0 + in.y1);
        title = text(saving ? kSaveTitle : kLoadTitle);
        icon = saving ? style->save_icon : style->load_icon;

        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        open_ = &*body.find_as<widgets::Button>("open");
        cancel_ = &*body.find_as<widgets::Button>("cancel");
        delete_ = &*body.find_as<widgets::Button>("delete");
        default_button = open_;
        cancel_button = cancel_;
        hover_ = &*body.find_as<widgets::Label>("hover");
        hover_->style.colour = style->line_colour;
        status_ = &*body.find_as<widgets::Label>("status");
        status_->style.colour = style->text_colour;

        // The save box and the list take the room the layout left for them, under the room's name.
        if (saving)
        {
            const auto room = body.find("file_name");
            const Placement where = room->placement;
            std::u16string help = room->tooltip;
            body.remove(&*room);
            name_box_ = &body.add<widgets::EditBox>("file_name");
            name_box_->skin = style->name_box;
            name_box_->focused_skin = style->name_box_focused;
            name_box_->font = style->font;
            name_box_->max_length = style->name_length;
            name_box_->allowed = name_characters();
            name_box_->tooltip = std::move(help);
            name_box_->placement = where;
        }
        const auto room = body.find("list");
        const Placement where = room->placement;
        body.remove(&*room);
        list_ = &body.add<widgets::ScrollArea>("list", style->scroll);
        list_->placement = where;
    }

    std::u16string FileDialog::text(std::string_view key) const
    {
        return std::u16string(strings_.get(key));
    }

    void FileDialog::set_files(std::vector<std::u16string> files, std::vector<bool> kept)
    {
        for (const Row* row : rows_)
            list_->content().remove(row);
        rows_.clear();
        files_ = std::move(files);
        read_.assign(files_.size(), false);
        kept_ = std::move(kept);
        kept_.resize(files_.size(), false);
        selected_.reset();
        last_clicked_.reset();
        renaming_.reset();
        for (usize i = 0; i < files_.size(); ++i)
        {
            Row& row = list_->content().add<Row>(std::format("row{}", i), &style_, shown_file_name(files_[i]));
            row.placement = top_left(0, static_cast<f32>(i) * style_.row_height, style_.row_width, style_.row_height);
            row.tooltip = text(kListTip);
            row.box->tooltip = text(kNameTip);
            row.box->enabled = !kept_[i];
            rows_.push_back(&row);
        }
        since_complete_ = files_.empty() ? std::optional { units::Seconds { } } : std::nullopt;
        show_status();
    }

    void FileDialog::set_file_name(std::u16string_view name)
    {
        if (name_box_ != nullptr)
            name_box_->text = shown_file_name(name);
    }

    void FileDialog::set_can_save(bool can)
    {
        can_save_ = can;
        if (mode_ == FileDialogMode::Save)
            open_->enabled = can;
    }

    void FileDialog::set_summary(usize index, std::optional<const save::SaveSummary&> summary, TextureId picture)
    {
        if (index >= rows_.size())
            return;
        Row& row = *rows_[index];
        row.picture = picture;
        row.set_lines(summary ? save_lines(&strings_, &*summary, twelve_hour_) : std::array<std::u16string, 3> { });
        read_[index] = true;
        if (std::ranges::all_of(read_, [](bool r) { return r; }))
            since_complete_ = units::Seconds { };
        show_status();
    }

    void FileDialog::show_status()
    {
        if (files_.empty())
        {
            status_->text = text(note_key_.empty() ? kNoFiles : note_key_);
            status_->style.colour = style_.text_colour;
            return;
        }
        if (!since_complete_)
        {
            const auto done = static_cast<usize>(std::ranges::count(read_, true));
            std::u16string s = text(kScanning);
            s = replaced(std::move(s), u"%d", number(std::min(done + 1, files_.size())));
            status_->text = replaced(std::move(s), u"%d", number(files_.size()));
            status_->style.colour = style_.text_colour;
            return;
        }
        if (*since_complete_ >= style_.complete_time)
        {
            status_->text = note_key_.empty() ? std::u16string { } : text(note_key_);
            status_->style.colour = style_.text_colour;
            return;
        }
        status_->text = text(kScanComplete);
        const f32 fade = std::clamp((*since_complete_ - (style_.complete_time - units::Seconds { 1 })).value, 0.0f, 1.0f);
        status_->style.colour = mix(style_.text_colour, style_.faded_colour, fade);
    }

    void FileDialog::select(usize index)
    {
        if (index >= rows_.size())
            return;
        for (usize i = 0; i < rows_.size(); ++i)
            rows_[i]->selected = i == index;
        selected_ = index;
        if (name_box_ != nullptr)
            name_box_->text = shown_file_name(files_[index]);
    }

    widgets::EditBox& FileDialog::row_name_box(usize index) const
    {
        return *rows_.at(index)->box;
    }

    const std::array<std::u16string, 3>& FileDialog::row_lines(usize index) const
    {
        return rows_.at(index)->lines;
    }

    void FileDialog::click_row(usize index)
    {
        if (index < rows_.size())
            rows_[index]->on_release({ }, true);
    }

    std::optional<std::u16string> FileDialog::take_open()
    {
        // Closed only now: closed during the update, the window would be gone before the owner asks.
        if (open_out_)
            close();
        return std::exchange(open_out_, std::nullopt);
    }

    std::optional<std::u16string> FileDialog::take_delete()
    {
        return std::exchange(delete_out_, std::nullopt);
    }

    std::optional<FileDialog::Rename> FileDialog::take_rename()
    {
        return std::exchange(rename_out_, std::nullopt);
    }

    void FileDialog::rename_failed()
    {
        if (renaming_ && *renaming_ < rows_.size())
            rows_[*renaming_]->box->text = shown_file_name(files_[*renaming_]);
        renaming_.reset();
        ask(Asking::Message, text(kRenameFailed), Answers::Ok);
    }

    void FileDialog::ask(Asking asking, std::u16string message, Answers answers)
    {
        if (question_ || !parent())
            return;
        std::vector<widgets::QuestionAnswer> buttons;
        if (answers == Answers::Ok)
            buttons.push_back({ text(kOk), style_.question.confirm_icon });
        else
            buttons = { { text(kYes), style_.question.confirm_icon }, { text(kNo), style_.question.cancel_icon } };
        question_ = &parent()->add<widgets::QuestionBox>(std::string(kQuestionName), &style_.question, std::move(message), buttons);
        asking_ = asking;
    }

    void FileDialog::open_chosen()
    {
        if (mode_ == FileDialogMode::Load)
        {
            if (selected_)
            {
                open_out_ = files_[*selected_];
            }
            return;
        }
        if (!can_save_)
            return;
        const std::u16string& name = name_box_->text;
        if (name.empty())
            return ask(Asking::Message, text(kNeedName), Answers::Ok);
        if (name.front() == u'.')
            return ask(Asking::Message, text(kNoDot), Answers::Ok);
        if (name.front() == u' ')
            return ask(Asking::Message, text(kNoSpace), Answers::Ok);
        const std::u16string file = with_save_extension(name, save_extension_);
        // Kept files are elsewhere: saving writes beside the others and never over them.
        for (usize i = 0; i < files_.size(); ++i)
        {
            if (!kept(i) && same_name(files_[i], file))
            {
                pending_ = files_[i];
                return ask(Asking::Replace, replaced(text(kReplace), u"%FILENAME%", shown_file_name(files_[i])), Answers::YesNo);
            }
        }
        open_out_ = file;
    }

    void FileDialog::answer(usize given)
    {
        const bool yes = given == 0;
        switch (asking_)
        {
            case Asking::Delete:
                if (yes)
                    delete_out_ = pending_;
                break;
            case Asking::Rename:
                if (yes)
                    rename_out_ = Rename { pending_, pending_new_ };
                else if (renaming_ && *renaming_ < rows_.size())
                    rows_[*renaming_]->box->text = shown_file_name(files_[*renaming_]);
                break;
            case Asking::Replace:
                if (yes)
                    open_out_ = pending_;
                break;
            case Asking::Message:
            case Asking::Nothing:
                break;
        }
        asking_ = Asking::Nothing;
    }

    void FileDialog::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        since_click_ += context.elapsed;
        if (since_complete_ && *since_complete_ < style_.complete_time)
        {
            *since_complete_ += context.elapsed;
            show_status();
        }

        if (question_ != nullptr)
        {
            if (const auto given = question_->take_answer())
            {
                question_ = nullptr; // It closes with the answer
                answer(*given);
            }
            return;
        }

        for (usize i = 0; i < rows_.size(); ++i)
        {
            if (!rows_[i]->take_click())
                continue;
            const bool twice = last_clicked_ == i && since_click_ <= style_.double_click;
            select(i);
            last_clicked_ = i;
            since_click_ = { };
            if (twice)
                open_chosen();
        }
        for (usize i = 0; i < rows_.size(); ++i)
        {
            widgets::EditBox& box = *rows_[i]->box;
            if (!box.take_commit() || kept(i))
                continue;
            const std::u16string old_name = shown_file_name(files_[i]);
            if (box.text == old_name)
                continue;
            renaming_ = i;
            if (box.text.empty())
            {
                rename_failed();
                continue;
            }
            pending_ = files_[i];
            // The file keeps its kind: renaming never makes a game's park look like one of ours.
            pending_new_ = box.text + files_[i].substr(files_[i].size() - extension_size(files_[i]));
            ask(Asking::Rename, replaced(replaced(text(kRenameFile), u"%OLDNAME%", old_name), u"%NEWNAME%", box.text), Answers::YesNo);
        }

        if (open_->take_click())
            open_chosen();
        if (cancel_->take_click())
            close();
        delete_->enabled = !selected_ || !kept(*selected_);
        if (delete_->take_click() && selected_ && !kept(*selected_))
        {
            pending_ = files_[*selected_];
            ask(Asking::Delete, replaced(text(kDeleteFile), u"%FILENAME%", shown_file_name(pending_)), Answers::YesNo);
        }

        hover_->text.clear();
        if (open_->hovered())
            hover_->text = text(mode_ == FileDialogMode::Save ? kSaveLabel : kOpenLabel);
        else if (cancel_->hovered())
            hover_->text = text(kCancelLabel);
        else if (delete_->hovered())
            hover_->text = text(kDeleteLabel);
    }

} // namespace rct3::ui::screens::dialogs
