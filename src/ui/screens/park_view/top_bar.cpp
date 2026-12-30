// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/top_bar.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/save_text.hpp"
#include "ui/temperature_text.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace rct3::ui::screens::park_view
{

    namespace
    {

        constexpr std::string_view kMonth = "Month"; ///< Followed by the month's number from 0
        constexpr std::string_view kYear = "Year";
        constexpr std::string_view kUnlimitedCash = "Cash_Unlimited";
        constexpr std::string_view kLastMonthProfit = "Rct3pp_LastMonthProfit";
        constexpr std::string_view kRatingHelp = "Toolbar_TT_ParkRating";
        constexpr std::string_view kEscapedHelp = "DartCam_DoTheDartCam";
        constexpr std::string_view kNoneEscapedHelp = "DartCam_NoAnimalsEscaped";
        constexpr std::string_view kDisplayHelp = "FireworkDisplay_WatchDisplay";
        constexpr std::string_view kNoDisplayHelp = "FireworkDisplay_NoDisplayPlaying";
        constexpr std::array<std::string_view, 7> kWeatherHelp = { "WeatherType_Sunny_TT", "WeatherType_SunnyCloudy_TT", "WeatherType_Cloudy_TT", "WeatherType_LightRain_TT", "WeatherType_HeavyRain_TT", "WeatherType_Thunderstorm_TT", "WeatherType_Snowstorm_TT" };

        constexpr f32 kSmallIcon = 16;
        /// What the money gives up of the room the day mode button takes.
        constexpr f32 kMoneyNarrows = 10;
        constexpr usize kMoneyAt = 6;                   ///< In ParkBar::after_day_mode_
        constexpr f32 kArcRadius = 24;                  ///< From the day mode button's middle to each mode's
        constexpr units::Radians kArcSpread { 0.8f };   ///< Between neighbouring modes in the arc
        constexpr units::Seconds kDoubleClick { 0.4f }; ///< A second click on the money this soon counts

        constexpr std::array<std::string_view, 4> kSpeedNames = { "Top_Pause", "Top_Play", "Top_FastForward", "Top_SuperFastForward" };

        enum class Held : u8
        {
            Button,
            Panel,
            Label,
        };
        struct HeldName
        {
            std::string_view name;
            Held held;
        };
        constexpr std::array kHeld {
            HeldName { "objective", Held::Button }, HeldName { "day_mode", Held::Button },  HeldName { kSpeedNames[0], Held::Button }, HeldName { kSpeedNames[1], Held::Button }, HeldName { kSpeedNames[2], Held::Button }, HeldName { kSpeedNames[3], Held::Button },  HeldName { "money", Held::Button },   HeldName { "rating", Held::Button }, HeldName { "escaped_animals", Held::Button }, HeldName { "watch_display", Held::Button }, HeldName { "highlight", Held::Button },
            HeldName { "money_rose", Held::Panel }, HeldName { "money_fell", Held::Panel }, HeldName { "thumb_down", Held::Panel },    HeldName { "thumb_up", Held::Panel },      HeldName { "weather", Held::Panel },       HeldName { "forecast_arrow", Held::Panel }, HeldName { "forecast", Held::Panel }, HeldName { "guests", Held::Label },  HeldName { "temperature", Held::Label },      HeldName { "date", Held::Label },
        };

        constexpr f32 kRightStart = park_bar::kLeftWidth + park_bar::kDividerWidth;

        std::u16string ascii(std::string_view s)
        {
            return strings::to_utf16(s);
        }

        usize weather_index(save::model::WeatherType t)
        {
            const auto i = static_cast<i32>(t);
            return i >= 0 && i < 7 ? static_cast<usize>(i) : 0;
        }

        Color mixed(Color a, Color b, f32 t)
        {
            const auto mix = [t](u8 x, u8 y) { return static_cast<u8>(std::lround(x + (y - x) * t)); };
            return { mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a) };
        }

    } // namespace

    std::u16string park_bar_date(const StringTable* strings, i32 month, i64 year, i32 minutes, bool twelve_hour)
    {
        std::u16string out(strings->get(std::format("{}{}", kMonth, month)));
        out += u", ";
        out += strings->get(kYear);
        out += ascii(std::format(" {}  ", year));
        out += clock_text(minutes, twelve_hour);
        return out;
    }

    std::u16string park_rating_help(const StringTable* strings, f32 rating, std::optional<const simulation::park::RatingParts&> parts)
    {
        std::u16string out(strings->get(kRatingHelp));
        out += ascii(std::format(" {}", std::lround(rating * simulation::park::kMaxRating)));
        if (!parts)
            return out;
        for (const RatingLine& line : kRatingLines)
        {
            const i32 value = (*parts).*line.part;
            if (!line.always && value == 0)
                continue;
            out += u'\n';
            out += strings->get(line.label);
            out += ascii(std::format(" {:+}", value));
        }
        out += u'\n';
        out += strings->get(kRatingScore);
        out += ascii(std::format(" {}", parts->total));
        return out;
    }

    ParkBarValues park_bar_values(const simulation::park::ParkState* state, f32 day_time, const StringTable* strings, const ParkBarUnits* units, std::optional<i64> last_month_profit)
    {
        ParkBarValues v;
        v.speed = state->speed;
        v.money = state->cash ? money_text(&units->currency, *state->cash) : std::u16string(strings->get(kUnlimitedCash));
        if (state->cash && last_month_profit)
        {
            if (*last_month_profit != 0)
                v.money_rose = *last_month_profit > 0;
            v.money_help = std::u16string(strings->get(kLastMonthProfit)) + u" " + money_text(&units->currency, units::Money { *last_month_profit });
        }
        v.guests = ascii(std::to_string(state->guests));
        v.rating = state->rating;
        if (state->rating)
            v.rating_help = park_rating_help(strings, *state->rating, state->rating_parts);
        if (state->temperature)
            v.temperature = temperature_text(state->temperature->value, units->fahrenheit);
        v.weather = state->weather;
        v.forecast = state->forecast;
        const auto minutes = static_cast<i32>(std::lround(day_time * save::model::kMinutesPerDay));
        v.date = park_bar_date(strings, state->date.month, state->date.year + 1, minutes, units->twelve_hour);
        return v;
    }

    std::expected<std::unique_ptr<Widget>, std::string> build_park_bar(const InterfaceLayout* layout, const Palette* palette, const StringTable* strings)
    {
        const BuildContext context { .palette = palette, .strings = strings };
        auto bar = build_part(layout, kParkBarPart, &context);
        if (!bar)
            return bar;
        for (const HeldName& need : kHeld)
        {
            const auto found = (*bar)->find(need.name);
            const Widget* widget = found ? &*found : nullptr;
            switch (need.held)
            {
                case Held::Button:
                    if (dynamic_cast<const widgets::Button*>(widget) == nullptr)
                        return std::unexpected(std::format("{} needs a button named {}", kParkBarPart, need.name));
                    break;
                case Held::Panel:
                    if (dynamic_cast<const widgets::Panel*>(widget) == nullptr)
                        return std::unexpected(std::format("{} needs a panel named {}", kParkBarPart, need.name));
                    break;
                case Held::Label:
                    if (dynamic_cast<const widgets::Label*>(widget) == nullptr)
                        return std::unexpected(std::format("{} needs a label named {}", kParkBarPart, need.name));
                    break;
            }
        }
        return bar;
    }

    ParkBar::ParkBar(std::string name, ParkBarStyle style, std::unique_ptr<Widget> bar, const StringTable* strings)
        : Widget(std::move(name))
        , style_(std::move(style))
        , strings_(*strings)
    {
        placement = { { 0.5f, 0, 0.5f, 0 }, { -park_bar::kWidth / 2, 0, park_bar::kWidth / 2, park_bar::kHeight } };
        while (!bar->children().empty())
            adopt(bar->remove(bar->children().front().get()));

        objective_ = core::as_pointer(find_as<widgets::Button>("objective"));
        day_mode_ = core::as_pointer(find_as<widgets::Button>("day_mode"));
        day_mode_->visible = false;
        // The modes open in an arc below the button, from Day on the left round to Night on the right.
        constexpr std::array<std::string_view, 3> kChoiceNames = { "park_hours", "day", "night" };
        constexpr std::array<f32, 3> kChoiceAngles = { 0, -kArcSpread.value, kArcSpread.value };
        for (usize i = 0; i < day_choices_.size(); ++i)
        {
            day_choices_[i] = &day_mode_->add<widgets::Button>(std::string(kChoiceNames[i]), std::string { }, style_.day_mode_icons[i]);
            day_choices_[i]->visible = false;
            const f32 middle = kSmallIcon / 2;
            const f32 x = std::round(middle + kArcRadius * std::sin(kChoiceAngles[i]));
            const f32 y = std::round(middle + kArcRadius * std::cos(kChoiceAngles[i]));
            day_choices_[i]->placement = top_left(x - middle, y - middle, kSmallIcon, kSmallIcon);
        }
        for (usize i = 0; i < speeds_.size(); ++i)
        {
            speeds_[i] = core::as_pointer(find_as<widgets::Button>(kSpeedNames[i]));
            speed_icons_[i] = speeds_[i]->icon;
        }
        money_trend_ = { core::as_pointer(find_as<widgets::Panel>("money_rose")), core::as_pointer(find_as<widgets::Panel>("money_fell")) };
        money_ = core::as_pointer(find_as<widgets::Button>("money"));
        guests_ = core::as_pointer(find_as<widgets::Label>("guests"));
        thumb_down_ = core::as_pointer(find_as<widgets::Panel>("thumb_down"));
        rating_area_ = core::as_pointer(find_as<widgets::Button>("rating"));
        thumb_up_ = core::as_pointer(find_as<widgets::Panel>("thumb_up"));
        temperature_ = core::as_pointer(find_as<widgets::Label>("temperature"));
        weather_ = core::as_pointer(find_as<widgets::Panel>("weather"));
        arrow_ = core::as_pointer(find_as<widgets::Panel>("forecast_arrow"));
        forecast_ = core::as_pointer(find_as<widgets::Panel>("forecast"));
        date_ = core::as_pointer(find_as<widgets::Label>("date"));
        escaped_ = core::as_pointer(find_as<widgets::Button>("escaped_animals"));
        display_ = core::as_pointer(find_as<widgets::Button>("watch_display"));
        highlight_ = core::as_pointer(find_as<widgets::Button>("highlight"));
        highlight_off_icon_ = highlight_->icon;

        after_day_mode_ = { speeds_[0], speeds_[1], speeds_[2], speeds_[3], money_trend_[0], money_trend_[1], money_, guests_, thumb_down_, rating_area_, thumb_up_ };
        for (usize i = 0; i < after_day_mode_.size(); ++i)
            home_[i] = after_day_mode_[i]->placement.offsets;

        show_speed();
        const ParkBarValues no_values;
        show(&no_values);
    }

    void ParkBar::show(const ParkBarValues* values)
    {
        const bool day = values->day_mode.has_value();
        if (day != day_mode_->visible)
        {
            day_mode_->visible = day;
            for (widgets::Button* b : day_choices_)
                b->visible = false;
            // Showing, the button takes its width and the gap before it; the money gives some of it back.
            f32 moved = 0;
            f32 narrowed = 0;
            if (day)
            {
                moved = day_mode_->placement.offsets.x1 - objective_->placement.offsets.x1;
                narrowed = kMoneyNarrows;
            }
            for (usize i = 0; i < after_day_mode_.size(); ++i)
            {
                Rect at = home_[i];
                if (i <= kMoneyAt)
                    at.x0 += moved;
                else
                    at.x0 += moved - narrowed;
                if (i < kMoneyAt)
                    at.x1 += moved;
                else
                    at.x1 += moved - narrowed;
                after_day_mode_[i]->placement.offsets = at;
            }
        }
        if (day)
            day_mode_->icon = style_.day_mode_icons[static_cast<usize>(*values->day_mode)];
        escaped_->enabled = values->animals_loose;
        escaped_->tooltip = strings_.get(values->animals_loose ? kEscapedHelp : kNoneEscapedHelp);
        display_->enabled = values->display_playing;
        display_->tooltip = strings_.get(values->display_playing ? kDisplayHelp : kNoDisplayHelp);
        speed_ = values->speed;
        show_speed();
        money_->text = values->money;
        money_->tooltip = values->money_help;
        money_trend_[0]->visible = values->money_rose == true;
        money_trend_[1]->visible = values->money_rose == false;
        for (widgets::Panel* trend : money_trend_)
            trend->tooltip = values->money_help;
        guests_->text = values->guests;
        temperature_->text = values->temperature;
        date_->text = values->date;

        rating_ = values->rating;
        rating_area_->visible = rating_.has_value();
        rating_area_->tooltip = rating_ ? values->rating_help : std::u16string { };

        const bool known = values->weather != save::model::WeatherType::Unknown;
        weather_->visible = known;
        weather_->skin = style_.weather_icons[weather_index(values->weather)];
        weather_->tooltip = known ? std::u16string(strings_.get(kWeatherHelp[weather_index(values->weather)])) : std::u16string { };
        const bool coming = known && values->forecast && *values->forecast != values->weather && *values->forecast != save::model::WeatherType::Unknown;
        arrow_->visible = coming;
        forecast_->visible = coming;
        if (coming)
        {
            forecast_->skin = style_.weather_icons[weather_index(*values->forecast)];
            forecast_->tooltip = strings_.get(kWeatherHelp[weather_index(*values->forecast)]);
        }
    }

    void ParkBar::show_speed()
    {
        // The pause button shows picked while paused; otherwise the button of the speed playing does.
        const usize picked = speed_.paused ? 0 : 1 + static_cast<usize>(speed_.speed);
        for (usize i = 0; i < speeds_.size(); ++i)
        {
            const std::string& selected = style_.picked_speed_icons[i];
            speeds_[i]->icon = i == picked && !selected.empty() ? selected : speed_icons_[i];
        }
    }

    bool ParkBar::covers(Point p) const
    {
        const Rect r = rect();
        const f32 dx = p.x - (r.x0 + park_bar::kLeftWidth + park_bar::kDividerWidth / 2);
        const f32 dy = p.y - r.y1;
        return dx * dx + dy * dy > park_bar::kNotchRadius * park_bar::kNotchRadius;
    }

    void ParkBar::update(const UpdateContext& context)
    {
        if (day_mode_->take_click())
        {
            const bool open = !day_choices_[0]->visible;
            for (widgets::Button* b : day_choices_)
                b->visible = open;
        }
        for (usize i = 0; i < day_choices_.size(); ++i)
        {
            if (!day_choices_[i]->take_click())
                continue;
            asked_day_ = static_cast<simulation::DayMode>(i);
            for (widgets::Button* b : day_choices_)
                b->visible = false;
        }
        if (since_money_click_)
            *since_money_click_ += context.elapsed;
        if (money_->take_click())
        {
            const bool twice = since_money_click_ && *since_money_click_ <= kDoubleClick;
            asked_finances_ = asked_finances_ || twice;
            // A third click starts a new pair.
            since_money_click_ = twice ? std::nullopt : std::optional { units::Seconds { } };
        }

        if (highlight_->take_click())
        {
            if (highlight_->on)
                highlight_->icon = style_.highlight_on_icon;
            else
                highlight_->icon = highlight_off_icon_;
        }

        const simulation::GameSpeed from = asked_.value_or(speed_);
        if (speeds_[0]->take_click())
            asked_ = simulation::pause_toggled(from);
        for (usize i = 1; i < speeds_.size(); ++i)
        {
            if (speeds_[i]->take_click())
                asked_ = simulation::playing(from, static_cast<simulation::Speed>(i - 1));
        }
    }

    void ParkBar::draw(DrawContext& context) const
    {
        const Rect r = rect();
        const f32 divider_end = r.x0 + kRightStart;
        skin::draw_skin(&context.list, context.skins.find(style_.left_frame), { r.x0, r.y0, r.x0 + park_bar::kLeftWidth, r.y1 });
        skin::draw_skin(&context.list, context.skins.find(style_.divider), { r.x0 + park_bar::kLeftWidth, r.y0, divider_end, r.y1 });
        skin::draw_skin(&context.list, context.skins.find(style_.right_frame), { divider_end, r.y0, r.x1, r.y1 });

        if (!rating_)
            return;
        // The rating fills its bar from the left, its colour going from low to high with it.
        const f32 t = std::clamp(*rating_, 0.0f, 1.0f);
        const Rect bar = rating_area_->rect();
        context.list.fill(bar, style_.rating_back);
        context.list.fill({ bar.x0, bar.y0, bar.x0 + std::round(bar.width() * t), bar.y1 }, mixed(style_.rating_low, style_.rating_high, t));
    }

} // namespace rct3::ui::screens::park_view
