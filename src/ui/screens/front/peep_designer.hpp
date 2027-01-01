// SPDX-License-Identifier: GPL-3.0-or-later
//
// The peep designer, opened from the front screen's Tools menu: where the player makes groups of guests (a
// family, friends) to come to their parks. It is no window: like the tutorials, it stands on a white disc in
// the top right of the front screen while the Tools menu stays open, and goes when that menu is left.
//
// It has two faces. The groups face picks a group from a drop-down list, makes a new one (asking its name), saves
// it (asking first) and deletes it (asking first); under it the group's members, the leader's row with a crown,
// and buttons to add a member (asking their name), delete one (asking first), edit one and make one the leader.
// The member face edits one member: which of the six kinds they are, their name, the head, body and legs they
// wear, and their skin, top and bottom colours, each stepped back and forth, whether they are shown in their
// swimsuit (whose parts and colours the steps then change), how intense they like their rides, and a button that
// picks everything at random. A picture of the member turning round stands on the left, on a shadow; the owner
// draws it. Round buttons sit on the disc's rim: the group buttons on its upper left, the member buttons on its
// lower right, the way back and the random button where those are on the member face.
//
// The designer knows nothing of files. The owner gives the groups and what each kind of person can wear with
// set_groups(), writes a group when take_save() says, and deletes the file of one take_delete() gives. Groups from
// the game's own folder are only read: saving one writes it among ours, and it cannot be deleted.
//
// Both faces are the layout part "front.peep_designer" (build_peep_designer), and the box asking for a name is
// "front.peep_name". The part is the disc's square, in the front screen's design units (front/layout.hpp);
// everything in it is placed and sized at the disc's scale.
#pragma once

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "park/person/group_editing.hpp"
#include "park/person/group_file.hpp"
#include "random/generator.hpp"
#include "ui/draw_list.hpp"
#include "ui/layout.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/dropdown.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/question_box.hpp"
#include "ui/widgets/tickbox.hpp"

#include <array>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::front
{

    struct PeepDesignerStyle
    {
        widgets::QuestionBoxStyle question; ///< Its window frames the box asking for a name too
        /// The disc's quarters round the buttons' centre: top left, top right, bottom left, bottom right.
        std::array<std::string, 4> quarters { };
        std::string button { }; ///< Skin of the round buttons on the rim, which swell under the pointer
        Color text_colour { };
        Color heading_colour { }; ///< Of the member face's headings, and the line under the kind picked
        Color shadow { };         ///< The disc the member stands on
        bool round = false;       ///< The front screen's design at one scale, as the screen under it is laid out
    };

    inline constexpr std::string_view kPeepDesignerPart = "front.peep_designer";
    inline constexpr std::string_view kPeepNamePart = "front.peep_name";

    /// A group as the designer holds it.
    struct DesignerGroup
    {
        park::person::GuestGroupFile file { };
        std::string file_name { }; ///< Of its file; empty until saved
        bool game_file = false;    ///< Read from the game's folder: never written or deleted there
    };

    /// The designer's insides, built from the layout's "front.peep_designer" part; an error when it lacks a widget
    /// the header of the part's file names.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_peep_designer(const InterfaceLayout* layout, const StringTable* strings);
    /// The insides of the box asking for a name, from "front.peep_name".
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_peep_name(const InterfaceLayout* layout, const StringTable* strings);

    class PeepDesigner : public Widget
    {
    public:
        /// `held` is what build_peep_designer gave; `layout` builds the boxes asking for names and must outlive the
        /// designer. `seed` starts the random button's picks.
        PeepDesigner(std::string name, const PeepDesignerStyle* style, std::unique_ptr<Widget> held, const InterfaceLayout* layout, const StringTable* strings, random::Seed seed);

        /// What the layout part holds, on the disc.
        [[nodiscard]] Widget& content() const
        {
            return *content_;
        }

        /// Shows these groups, the first picked.
        void set_groups(std::vector<DesignerGroup> groups, park::person::GroupWardrobe wardrobe);

        [[nodiscard]] const std::vector<DesignerGroup>& groups() const
        {
            return groups_;
        }
        [[nodiscard]] std::optional<usize> picked_group() const
        {
            return group_;
        }
        /// The member the member face shows, while it is shown.
        [[nodiscard]] std::optional<const park::person::GroupMember&> edited_member() const;
        /// Whether the member is shown in their swimsuit.
        [[nodiscard]] bool swimsuit() const
        {
            return swimsuit_->ticked;
        }

        /// The group to write, once for each confirmed save; it is no longer the game's once written.
        [[nodiscard]] std::optional<usize> take_save();
        /// Records that group `index` was written as `file_name`.
        void saved(usize index, std::string file_name);
        /// A group deleted, once for each confirmed delete, for the owner to delete its file.
        [[nodiscard]] std::optional<DesignerGroup> take_delete();

        /// Where the picture of the member goes, and what it shows; 0 for nothing.
        [[nodiscard]] Rect preview_rect() const;
        void show_preview(TextureId texture)
        {
            preview_ = texture;
        }

        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

    private:
        class NamePrompt;
        enum class Asking : u8
        {
            Nothing,
            NewGroup,
            NewMember,
            SaveGroup,
            DeleteGroup,
            DeleteMember,
        };

        [[nodiscard]] std::u16string text(std::string_view key) const;
        [[nodiscard]] park::person::GuestGroupFile* group();
        void ask_name(Asking asking, std::string_view message, std::string_view default_name);
        void ask(Asking asking, std::u16string question);
        void answer(std::optional<std::u16string> name);
        void show_groups();
        void show_members(std::optional<usize> picked);
        void show_member();
        void edit_member();

        struct Placed
        {
            Widget* widget = nullptr;
            Rect design; ///< In the disc's square, as the layout part gives it
        };

        PeepDesignerStyle style_;
        const InterfaceLayout& layout_;
        const StringTable& strings_;
        random::RandomState random_;
        std::vector<DesignerGroup> groups_;
        park::person::GroupWardrobe wardrobe_;
        std::optional<usize> group_;
        std::optional<usize> member_; ///< Edited on the member face
        Widget* content_ = nullptr;
        std::vector<Placed> placed_;
        Widget* groups_page_ = nullptr;
        Widget* member_page_ = nullptr;
        widgets::Dropdown* group_list_ = nullptr;
        widgets::ListBox* members_ = nullptr;
        widgets::Button* new_group_ = nullptr;
        widgets::Button* delete_group_ = nullptr;
        widgets::Button* save_group_ = nullptr;
        widgets::Button* add_member_ = nullptr;
        widgets::Button* delete_member_ = nullptr;
        widgets::Button* edit_member_ = nullptr;
        widgets::Button* make_leader_ = nullptr;
        widgets::Button* back_ = nullptr;
        widgets::Button* random_button_ = nullptr;
        std::array<widgets::Button*, park::person::kPersonKindCount> kinds_ { };
        widgets::EditBox* name_ = nullptr;
        std::array<std::array<widgets::Button*, 2>, 3> parts_ { };   ///< Head, body, legs: back, on
        std::array<std::array<widgets::Button*, 2>, 3> colours_ { }; ///< Skin, top, bottom: back, on
        widgets::Tickbox* swimsuit_ = nullptr;
        widgets::Dropdown* intensity_ = nullptr;
        Widget* preview_area_ = nullptr;
        TextureId preview_ = 0;
        Widget* prompt_ = nullptr; ///< The box asking, while it is open
        Asking asking_ = Asking::Nothing;
        std::optional<usize> save_out_;
        std::optional<DesignerGroup> delete_out_;
    };

} // namespace rct3::ui::screens::front
