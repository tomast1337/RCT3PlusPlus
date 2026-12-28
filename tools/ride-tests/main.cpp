// SPDX-License-Identifier: GPL-3.0-or-later
//
// ride-tests: the test results of each rated ride in saved parks, beside the ratings the park gave it, as CSV.
//
//   ride-tests SAVE...
//
// One row per tracked ride with a valid test lap and valid ratings, with its place in the park's rides, its name and
// whether its Low friction is ticked. tools/ratings-fit/fit.py fits the ride rating model's weights to these rows.
#include "core/types.hpp"
#include "logging/log.hpp"
#include "save/model/rides.hpp"
#include "save/save_file.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

namespace
{
    // Reports go out as plain lines, problems to standard error.
    const rct3::logging::Logger out = rct3::logging::logger("ride-tests");
} // namespace

using namespace rct3;

int main(int argc, char** argv)
{
    const rct3::logging::Config config { .memory_capacity = 0, .plain = true };
    rct3::logging::configure(&config);
    if (argc < 2)
    {
        out.error("usage: ride-tests SAVE...");
        return 2;
    }
    out.info("save,type,excitement,intensity,nausea,max_speed,average_speed,ride_time,ride_length,max_positive_vertical,max_negative_vertical,max_lateral,air_time,drop_count,highest_drop,inversion_count,lift_hill_count,index,name,low_friction");
    i32 failed = 0;
    for (i32 i = 1; i < argc; ++i)
    {
        std::ifstream in(argv[i], std::ios::binary);
        const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto file = save::read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
        if (!file)
        {
            out.error("{}: {}", argv[i], raw.empty() ? "cannot read" : save::to_string(file.error()));
            ++failed;
            continue;
        }
        const save::ObjectIndex index(&*file);
        const auto rides = save::model::load_rides(&*file, &index);
        if (!rides)
        {
            out.error("{}: cannot load rides", argv[i]);
            ++failed;
            continue;
        }
        const std::string name = std::filesystem::path(argv[i]).filename().string();
        for (usize index = 0; index < rides->rides.size(); ++index)
        {
            const save::model::Ride& ride = rides->rides[index];
            const auto& t = ride.stats.last_lap;
            if (ride.kind != save::model::RideKind::Tracked || !ride.assessment.valid || !t || t->max_speed <= 0)
                continue;
            out.info(
                "\"{}\",\"{}\",{:g},{:g},{:g},{:g},{:g},{:g},{:g},{:g},{:g},{:g},{:g},{:d},{:g},{:d},{:d},{},\"{}\",{:d}", name, ride.base.symbol, static_cast<f64>(ride.assessment.excitement), static_cast<f64>(ride.assessment.intensity), static_cast<f64>(ride.assessment.nausea), static_cast<f64>(t->max_speed), static_cast<f64>(t->average_speed), static_cast<f64>(t->ride_time.value), static_cast<f64>(t->ride_length.value), static_cast<f64>(t->max_positive_vertical),
                static_cast<f64>(t->max_negative_vertical), static_cast<f64>(t->max_lateral), static_cast<f64>(t->air_time.value), t->drop_count, static_cast<f64>(t->highest_drop.value), t->inversion_count, t->lift_hill_count, index, ride.base.name, ride.options.low_friction);
        }
    }
    return failed == argc - 1 ? 1 : 0;
}
