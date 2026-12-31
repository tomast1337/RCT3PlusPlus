// SPDX-License-Identifier: GPL-3.0-or-later
#include "config/option_effects.hpp"

#include "core/types.hpp"

#include <array>

namespace rct3::config
{

    namespace
    {

        using O = game::GameOption;

        constexpr std::array kActedOn = {
            O::Fullscreen,       // The window
            O::Currency,         // Money in the park's windows
            O::DistanceUnits,    // Lengths and speeds
            O::TemperatureUnits, // The weather
            O::Brightness,       // The whole screen as it shows
            O::GameVolume,       // The master volume
            O::MusicVolume,
            O::InterfaceVolume,
            O::CycleMenuMusic,
            O::ShuffleBackgroundMusic,
            O::MenuTrack,
            O::Cheats, // Guests' cheat names and the developer windows' editors
            O::PathCameraFollow,
            O::AutoScrollAtEdge, // The park's camera
            O::GraphicsQuality,  // Only which rows the window shows, for now
            O::ShowDetailLevels, // Likewise
            O::Trees3D,          // When a park loads
            O::OffMapTrees,
            O::Clouds,
            O::Sky,
            O::Mountains,
            O::DayNight,
            O::ReflectiveWater, // The water
            O::ReflectBackground,
            O::ReflectTerrain,
            O::ReflectScenery,
            O::ReflectPeople,
            O::ReflectAnimals,
            O::WaterBumps,
            O::Refraction,
            O::WaterDroplets,
            O::ReflectParticles,
            O::FlowingWaterEnvironment,
            O::SimpleTerrain,    // The ground, when a park loads
            O::LaserOcclusion,   // The fireworks' lasers
            O::ImposterDistance, // Where walls and fences take their coarsest look
            O::Shadows,
            O::BlendShadows,
            O::DetailBlendBand, // Scenery between levels of detail
            O::PeopleDetail,    // How far each kind's levels reach
            O::PeopleDistance,
            O::AnimalDetail,
            O::AnimalDistance,
            O::VegetationDetail,
            O::VegetationDistance,
            O::FenceDetail,
            O::FenceDistance,
            O::BuildingDetail,
            O::BuildingDistance,
            O::PathDetail,
            O::PathDistance,
            O::SceneryDetail,
            O::SceneryDistance,
            O::SupportDetail,
            O::SupportDistance,
            O::TrackDetail,
            O::TrackDistance,
            O::RideDetail,
            O::RideDistance,
            O::Bloom,
            O::AmbientOcclusion,
            O::ParticleBudget,
            O::WaterfallDetail,
            O::LightShafts,
            O::AntiAliasing, // The screen's passes
            O::RenderScale,
            O::SmoothScaling,
            O::Upscaling,
            O::Sharpness,
            O::SurfaceDetail, // The lit shaders
            O::TextureDetail, // When a park loads
        };

    } // namespace

    std::span<const game::GameOption> acted_on_options()
    {
        return kActedOn;
    }

    std::bitset<game::kGameOptionCount> inert_options()
    {
        std::bitset<game::kGameOptionCount> inert;
        inert.set();
        for (const game::GameOption o : kActedOn)
            inert.reset(static_cast<usize>(o));
        return inert;
    }

} // namespace rct3::config
