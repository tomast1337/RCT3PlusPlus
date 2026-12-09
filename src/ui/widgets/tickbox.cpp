// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/tickbox.hpp"

namespace rct3::ui::widgets
{

    Tickbox::Tickbox(std::string name, std::string box, std::string tick)
        : Widget(std::move(name))
        , box(std::move(box))
        , tick(std::move(tick))
    {
    }

    bool Tickbox::take_change()
    {
        if (changes_ == 0)
            return false;
        --changes_;
        return true;
    }

    void Tickbox::on_release(Point, bool inside)
    {
        if (inside)
            flip();
    }

    bool Tickbox::on_key(const KeyPress& key)
    {
        if (key.key != Key::Space && key.key != Key::Enter)
            return false;
        flip();
        return true;
    }

    void Tickbox::flip()
    {
        ticked = !ticked;
        ++changes_;
    }

    void Tickbox::draw(DrawContext& context) const
    {
        const Color tint = !enabled ? hex("#808080a0") : pressed() ? hex("#bebebe") : kWhite;
        skin::draw_skin(&context.list, context.skins.find(box), rect(), tint);
        if (ticked)
            skin::draw_skin(&context.list, context.skins.find(tick), rect(), tint);
    }

} // namespace rct3::ui::widgets
