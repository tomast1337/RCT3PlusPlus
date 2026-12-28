// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/top_bar.hpp"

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
        constexpr std::string_view kObjectiveHelp = "PID_TT_ObjectiveTabPopUp";
        constexpr std::array<std::string_view, 4> kSpeedHelp = { "Playing_PauseHelp", "Playing_PlayHelp", "Playing_FastForwardHelp", "Playing_SuperFastForwardHelp" };
        constexpr std::string_view kGuestsHelp = "Toolbar_TT_GuestsInPark";
        constexpr std::string_view kDayModeHelp = "Toolbar_TT_DayNight";
        constexpr std::string_view kRatingHelp = "Toolbar_TT_ParkRating";
        constexpr std::string_view kHighlightHelp = "Toolbar_TT_AvatarHighlight";
        constexpr std::string_view kEscapedHelp = "DartCam_DoTheDartCam";
        constexpr std::string_view kNoneEscapedHelp = "DartCam_NoAnimalsEscaped";
        constexpr std::string_view kDisplayHelp = "FireworkDisplay_WatchDisplay";
        constexpr std::string_view kNoDisplayHelp = "FireworkDisplay_NoDisplayPlaying";
        constexpr std::array<std::string_view, 7> kWeatherHelp = { "WeatherType_Sunny_TT", "WeatherType_SunnyCloudy_TT", "WeatherType_Cloudy_TT", "WeatherType_LightRain_TT", "WeatherType_HeavyRain_TT", "WeatherType_Thunderstorm_TT", "WeatherType_Snowstorm_TT" };

        // Where things sit in the bar, left to right: each item's size and the room before it.
        constexpr f32 kStart = 5;  ///< Before the first item of each part
        constexpr f32 kWide = 5;   ///< Between buttons and groups
        constexpr f32 kNarrow = 2; ///< Between readouts
        constexpr f32 kSmallIcon = 16;
        constexpr std::array<f32, 4> kSpeedWidths = { 8, 8, 13, 17 };
        constexpr f32 kSpeedHeight = 13;
        constexpr f32 kMoneyWidth = 100;
        constexpr f32 kNarrowMoneyWidth = 90; ///< While the day mode button shows
        /// The arrow before the money, out of its width. Chosen by eye: square, as tall as the money's figures.
        constexpr f32 kTrendWidth = 9;
        constexpr f32 kTrendHeight = 9;
        constexpr f32 kArcRadius = 24;                  ///< From the day mode button's middle to each mode's
        constexpr units::Radians kArcSpread { 0.8f };   ///< Between neighbouring modes in the arc
        constexpr units::Seconds kDoubleClick { 0.4f }; ///< A second click on the money this soon counts
        constexpr f32 kGuestsWidth = 40;
        constexpr f32 kThumbWidth = 12;
        constexpr f32 kThumbHeight = 15;
        constexpr f32 kRatingWidth = 25;
        constexpr f32 kRatingHeight = 10;
        constexpr f32 kTemperatureWidth = 35;
        constexpr f32 kWeatherSize = 20;
        constexpr f32 kArrowWidth = 9;
        constexpr f32 kDateWidth = 210;
        constexpr f32 kEndGap = 7;         ///< After the highlights button, at the bar's right end
        constexpr f32 kEscapedBefore = 36; ///< From the escaped animals button's left edge to the highlights button's
        constexpr f32 kDisplayBefore = 18; ///< And the fireworks button's, between them

        constexpr f32 kRightStart = park_bar::kLeftWidth + park_bar::kDividerWidth;

        /// Top of an item `height` tall centred above the frame's lower edge.
        f32 centred_top(f32 height)
        {
            return std::round((park_bar::kHeight - park_bar::kLowerEdge - height) / 2);
        }

        /// Places `w` at `x`, centred up and down, and returns where the next item may start.
        f32 put(Widget* w, f32 x, f32 width, f32 height)
        {
            w->placement = top_left(x, centred_top(height), width, height);
            return x + width;
        }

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

    ParkBar::ParkBar(std::string name, ParkBarStyle style, const StringTable* strings)
        : Widget(std::move(name))
        , style_(std::move(style))
        , strings_(*strings)
    {
        placement = { { 0.5f, 0, 0.5f, 0 }, { -park_bar::kWidth / 2, 0, park_bar::kWidth / 2, park_bar::kHeight } };

        const auto label = [&](std::string label_name, Align align) -> widgets::Label& {
            widgets::Label& l = add<widgets::Label>(std::move(label_name), std::u16string { });
            l.style = { style_.text_colour, align, Align::Centre, false };
            return l;
        };

        objective_ = &add<widgets::Button>("objective", std::string { }, style_.objective_icon);
        objective_->icon_scale = 0.4f;
        objective_->tooltip = strings_.get(kObjectiveHelp);
        day_mode_ = &add<widgets::Button>("day_mode", std::string { });
        day_mode_->tooltip = strings_.get(kDayModeHelp);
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
            speeds_[i] = &add<widgets::Button>(style_.speed_icons[i], std::string { }, style_.speed_icons[i]);
            speeds_[i]->tooltip = strings_.get(kSpeedHelp[i]);
        }
        for (usize i = 0; i < money_trend_.size(); ++i)
        {
            money_trend_[i] = &add<widgets::Panel>(i == 0 ? "money_rose" : "money_fell", style_.money_trend_icons[i]);
            money_trend_[i]->visible = false;
        }
        money_ = &add<widgets::Button>("money", std::string { });
        money_->text_colour = style_.text_colour;
        guests_ = &label("guests", Align::Centre);
        guests_->tooltip = strings_.get(kGuestsHelp);
        thumb_down_ = &add<widgets::Panel>("thumb_down", style_.thumb_down);
        rating_area_ = &add<widgets::Button>("rating", std::string { });
        thumb_up_ = &add<widgets::Panel>("thumb_up", style_.thumb_up);
        place_left();

        f32 x = kRightStart;
        temperature_ = &label("temperature", Align::Centre);
        x = put(temperature_, x, kTemperatureWidth, park_bar::kHeight - park_bar::kLowerEdge);
        weather_ = &add<widgets::Panel>("weather", std::string { });
        x = put(weather_, x, kWeatherSize, kWeatherSize);
        arrow_ = &add<widgets::Panel>("forecast_arrow", style_.forecast_arrow);
        x = put(arrow_, x, kArrowWidth, kWeatherSize);
        forecast_ = &add<widgets::Panel>("forecast", std::string { });
        x = put(forecast_, x, kWeatherSize, kWeatherSize);
        date_ = &label("date", Align::Centre);
        put(date_, x, kDateWidth, park_bar::kHeight - park_bar::kLowerEdge);
        escaped_ = &add<widgets::Button>("escaped_animals", std::string { }, style_.escaped_icon);
        put(escaped_, park_bar::kWidth - kEndGap - kSmallIcon - kEscapedBefore, kSmallIcon, kSmallIcon);
        display_ = &add<widgets::Button>("watch_display", std::string { }, style_.display_icon);
        put(display_, park_bar::kWidth - kEndGap - kSmallIcon - kDisplayBefore, kSmallIcon, kSmallIcon);
        highlight_ = &add<widgets::Button>("highlight", std::string { }, style_.highlight_icons[0]);
        highlight_->toggle = true;
        highlight_->tooltip = strings_.get(kHighlightHelp);
        put(highlight_, park_bar::kWidth - kEndGap - kSmallIcon, kSmallIcon, kSmallIcon);
        // Their pictures are drawn for big buttons; these three are small.
        for (widgets::Button* b : { escaped_, display_, highlight_ })
            b->icon_fit = kSmallIcon;

        show_speed();
        const ParkBarValues no_values;
        show(&no_values);
    }

    void ParkBar::place_left()
    {
        const bool day = day_mode_->visible;
        f32 x = put(objective_, kStart, kSmallIcon, kSmallIcon);
        // Hidden, the day mode button takes no room.
        x = put(day_mode_, day ? x + kWide : x, day ? kSmallIcon : 0, kSmallIcon);
        for (usize i = 0; i < speeds_.size(); ++i)
            x = put(speeds_[i], x + kWide, kSpeedWidths[i], kSpeedHeight);
        for (widgets::Panel* trend : money_trend_)
            put(trend, x + kNarrow, kTrendWidth, kTrendHeight);
        x = put(money_, x + kNarrow + kTrendWidth, (day ? kNarrowMoneyWidth : kMoneyWidth) - kTrendWidth, park_bar::kHeight - park_bar::kLowerEdge);
        x = put(guests_, x + kNarrow, kGuestsWidth, park_bar::kHeight - park_bar::kLowerEdge);
        x = put(thumb_down_, x + kWide, kThumbWidth, kThumbHeight);
        x = put(rating_area_, x + kNarrow, kRatingWidth, kRatingHeight);
        put(thumb_up_, x + kNarrow, kThumbWidth, kThumbHeight);
    }

    void ParkBar::show(const ParkBarValues* values)
    {
        const bool day = values->day_mode.has_value();
        if (day != day_mode_->visible)
        {
            day_mode_->visible = day;
            for (widgets::Button* b : day_choices_)
                b->visible = false;
            place_left();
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
            speeds_[i]->icon = i == picked && !selected.empty() ? selected : style_.speed_icons[i];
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
            highlight_->icon = style_.highlight_icons[highlight_->on ? 1 : 0];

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
