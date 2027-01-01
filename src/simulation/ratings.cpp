// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/ratings.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <span>

namespace rct3::simulation
{

    namespace
    {
        using units::kGravity;
        constexpr std::string_view kModelPath = "simulation/ride_ratings.json";
        constexpr std::string_view kFallbackFamily = "default";
        constexpr std::array<std::string_view, 3> kRatingNames { "excitement", "intensity", "nausea" };

        std::optional<usize> feature_index(std::string_view name)
        {
            const auto at = std::ranges::find(kRatingFeatures, name);
            return at == kRatingFeatures.end() ? std::nullopt : std::optional(static_cast<usize>(at - kRatingFeatures.begin()));
        }

        /// The features named in `object`, as numbers; an error for a name the model does not know.
        std::expected<RatingFeatures, std::string> read_features(const config::Json* object, std::string_view what)
        {
            RatingFeatures out { };
            if (!object->is_object())
                return std::unexpected(std::format("{} is not an object", what));
            for (const auto& [name, value] : object->items())
            {
                const auto at = feature_index(name);
                if (!at)
                    return std::unexpected(std::format("{}: no feature {}", what, name));
                if (!value.is_number())
                    return std::unexpected(std::format("{}: {} is not a number", what, name));
                out[*at] = value.get<f32>();
            }
            return out;
        }

        bool same_ignoring_case(std::string_view a, std::string_view b)
        {
            return std::ranges::equal(a, b, [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
        }
    } // namespace

    std::expected<RatingModel, std::string> parse_rating_model(std::string_view json)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        RatingModel model;
        if (!root->contains("features") || !root->contains("families"))
            return std::unexpected("needs features and families");
        // Every feature has a cap; one left out reads as no cap.
        model.caps.fill(std::numeric_limits<f32>::max());
        const auto caps = read_features(&(*root)["features"], "features");
        if (!caps)
            return std::unexpected(caps.error());
        for (const auto& [name, _] : (*root)["features"].items())
            model.caps[*feature_index(name)] = (*caps)[*feature_index(name)];
        if (root->contains("intensity_penalty"))
        {
            const auto& penalty = (*root)["intensity_penalty"];
            for (const auto& bound : penalty.value("bounds", config::Json::array()))
                if (bound.is_number())
                    model.penalty_bounds.push_back(bound.get<f32>());
            model.penalty_keep = penalty.value("keep", 1.0f);
        }
        if (root->contains("broken_down"))
            model.broken_nausea = (*root)["broken_down"].value("nausea", 1.0f);
        const auto& families = (*root)["families"];
        if (!families.is_object())
            return std::unexpected("families is not an object");
        for (const auto& [name, family] : families.items())
        {
            RatingModel::Family& out = model.families.emplace_back();
            out.name = name;
            for (const auto& type : family.value("types", config::Json::array()))
                if (type.is_string())
                    out.types.push_back(type.get<std::string>());
            for (usize k = 0; k < kRatingNames.size(); ++k)
            {
                if (!family.contains(kRatingNames[k]))
                    continue;
                const auto weights = read_features(&family[kRatingNames[k]], std::format("{} {}", name, kRatingNames[k]));
                if (!weights)
                    return std::unexpected(weights.error());
                out.weights[k] = *weights;
            }
        }
        return model;
    }

    const RatingModel& builtin_rating_model()
    {
        // Parsed once: the embedded file never changes while the program runs.
        static const RatingModel model = [] {
            const auto file = assets::embedded_file(kModelPath);
            auto parsed = file ? parse_rating_model(assets::as_text(*file)) : std::unexpected(std::string("not built in"));
            if (!parsed)
                logging::logger("simulation").error("ride ratings: {}", parsed.error());
            return parsed.value_or(RatingModel { });
        }();
        return model;
    }

    RatingFeatures rating_features(const save::model::TestResults* t)
    {
        return {
            1, t->max_speed, t->average_speed, t->ride_time.value, t->ride_length.value, std::max(t->max_positive_vertical / kGravity.value - 1, 0.0f), std::abs(t->max_negative_vertical) / kGravity.value, std::abs(t->max_lateral) / kGravity.value, t->air_time.value, static_cast<f32>(t->drop_count), t->highest_drop.value, static_cast<f32>(t->inversion_count), static_cast<f32>(t->lift_hill_count),
        };
    }

    // An approximation of the original's ratings, not a copy: weights fitted to saved parks, so expect a ride's
    // ratings to differ from what the same ride showed in the original game.
    Ratings rate(const RatingModel* model, std::string_view type, const save::model::TestResults* test)
    {
        const auto in = [&](const RatingModel::Family& f) { return std::ranges::any_of(f.types, [&](const std::string& t) { return same_ignoring_case(t, type); }); };
        auto family = std::ranges::find_if(model->families, in);
        if (family == model->families.end())
            family = std::ranges::find(model->families, kFallbackFamily, &RatingModel::Family::name);
        if (family == model->families.end())
            return { };
        const RatingFeatures raw = rating_features(test);
        std::array<f32, 3> sums { };
        for (usize k = 0; k < sums.size(); ++k)
            for (usize i = 0; i < raw.size(); ++i)
                sums[k] += family->weights[k][i] * std::min(raw[i], model->caps[i]);
        Ratings r { std::max(sums[0], 0.0f), std::max(sums[1], 0.0f), std::max(sums[2], 0.0f) };
        for (const f32 bound : model->penalty_bounds)
            if (r.intensity >= bound)
                r.excitement *= model->penalty_keep;
        return r;
    }

    Ratings rate_flat(const RatingModel* model, const FlatRideRatings* items, u32 circuits, units::Seconds round, units::Share scenery, RideWorking working)
    {
        const auto n = static_cast<f32>(circuits);
        const f32 share = std::clamp(scenery.value, 0.0f, 1.0f);
        const auto sum = [&](f32 Ratings::* part) { return items->fixed.*part + n * items->per_circuit.*part + round.value * items->per_second.*part + share * items->scenery.*part; };
        Ratings r { std::max(sum(&Ratings::excitement), 0.0f), std::max(sum(&Ratings::intensity), 0.0f), std::max(sum(&Ratings::nausea), 0.0f) };
        if (working == RideWorking::BrokenDown)
            r.nausea *= model->broken_nausea;
        for (const f32 bound : model->penalty_bounds)
            if (r.intensity >= bound)
                r.excitement *= model->penalty_keep;
        return r;
    }

    units::Share scenery_share(const FlatRideRatings* items, u32 circuits, units::Seconds round, f32 excitement)
    {
        if (items->scenery.excitement <= 0)
            return { };
        const f32 without = items->fixed.excitement + static_cast<f32>(circuits) * items->per_circuit.excitement + round.value * items->per_second.excitement;
        return { std::clamp((excitement - without) / items->scenery.excitement, 0.0f, 1.0f) };
    }

    std::optional<save::model::TestResults> test_lap(Coaster c, f32 most)
    {
        c.running = true;
        c.at = c.start;
        c.travelled = 0;
        c.speed = 0;
        save::model::TestResults t;
        constexpr f32 kStep = 0.25f;
        // The drop going on: from the highest point since the track last rose.
        f32 top = 0;
        f32 last = 0;
        bool first = true;
        const auto height = [&] {
            const auto after = std::ranges::upper_bound(c.distance, c.at);
            const auto i = static_cast<usize>(std::clamp<std::ptrdiff_t>(after - c.distance.begin() - 1, 0, static_cast<std::ptrdiff_t>(c.distance.size()) - 1));
            return c.height[i];
        };
        const auto end_drop = [&] {
            if (top - last >= kSmallestDrop.value)
            {
                ++t.drop_count;
                t.highest_drop.value = std::max(t.highest_drop.value, top - last);
            }
        };
        std::vector<Carriage> carriages = carriages_of(&c);
        for (i32 step = 1; static_cast<f32>(step) * kStep <= most; ++step)
        {
            const f32 time = static_cast<f32>(step) * kStep;
            lower_carriages(&c, carriages, kStep);
            const bool back = drive(&c, kStep, std::numeric_limits<f32>::infinity(), carriages);
            t.max_speed = std::max(t.max_speed, std::abs(c.speed));
            const f32 h = height();
            if (first || h > last)
            {
                if (!first)
                    end_drop();
                top = h;
                first = false;
            }
            last = h;
            if (back)
            {
                end_drop();
                t.ride_time = { time };
                t.ride_length = { c.length() };
                t.average_speed = t.ride_length.value / time;
                return t;
            }
        }
        return std::nullopt;
    }

} // namespace rct3::simulation
