// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's firework displays (particles/display.hpp), put on as scheduled: on each day of a month a display
// runs in, a message tells the player a little before its start time that it is about to begin, and once the time
// of day reaches its start the display plays to its music. It plays once a day, and displays due at the same time play together, each on its own clock, as a saved
// park with many displays set for one hour holds them all started. A park saved during a show goes on with it. Each shot sets its firework effect off from its tube of the launcher placed in the park; the effect
// itself carries the shell up and bursts it. A laser shot shines its beams from its tube for the laser's run, drawn
// after the world as thin lines of light added to what is behind them. A drawing laser sweeps its one beam over its
// pictures, and where the beam lands on the ground it leaves a spot of light that fades over a few seconds, so the
// picture stays a moment after the beam has passed. Every shot leaves along its tube as the launcher is aimed at that
// moment of the show (particles::aim_at). A launcher taken away leaves its shots out.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "park/camera.hpp"
#include "park/object/mesh.hpp"
#include "particles/display.hpp"
#include "render/device.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::save
{
    struct SaveFile;
} // namespace rct3::save

namespace rct3::scene::park
{

    struct ParkScene;

    /// Text key of the message a display about to begin posts; its icon takes the camera to the show once it plays.
    inline constexpr std::string_view kDisplayMessage = "FireworkDisplay_AboutToStart";

    struct ParkFireworks
    {
        struct Playing
        {
            usize display = 0;                ///< In `displays`
            particles::DisplayRun run { };    ///< By the frames, firing its effects
            particles::DisplayRun ticked { }; ///< By the park's ticks, for the guests who see its shots
            glm::vec3 centre { 0.0f };        ///< Among its launchers, on the ground
            u32 ticks_left = 0;               ///< Of the park's, before it ends and guests stop watching it
        };

        /// A laser shot of the display playing, shining.
        struct Shining
        {
            usize display = 0; ///< In `displays`
            usize shot = 0;    ///< In its display's shots, which carries the laser
            save::model::PlacedObjectIndex object { };
            usize tube = 0;
            f32 shot_at = 0; ///< park_clock when it was shot
            f32 traced = 0;  ///< Seconds into its run up to which a drawing laser has left its spots
        };

        /// Where a drawing laser's beam landed: the picture it leaves.
        struct Spot
        {
            glm::vec3 from { 0.0f }; ///< The tube it shone from
            glm::vec3 at { 0.0f };
            glm::vec3 light { 0.0f };
            f32 laid_at = 0; ///< park_clock
        };

        struct BeamCorner
        {
            glm::vec3 position { 0.0f };
            glm::vec4 colour { 0.0f };
        };

        std::vector<particles::Display> displays;
        // shortcut: kept for a re-save, never played; play each with its show once what it does there is checked in
        // game.
        std::vector<particles::Display> show_displays; ///< The show rides' own
        std::vector<u8> played_today;                  ///< By display: started today, so a day starts it once
        std::vector<u8> posted_message;                ///< By display: told the player it is about to begin, and not started since
        std::vector<Playing> playing;
        std::vector<Shining> lasers;
        std::vector<Spot> spots;
        std::vector<glm::vec3> ways;          ///< A laser's beams, filled again for each
        std::vector<BeamCorner> beam_corners; ///< The beams' triangles, built again each frame
        bool occluded = true;                 ///< The Laser occlusion option: beams stop at the ground and scenery in their way
        render::PipelineHandle beams;
    };

    /// The displays `saved` keeps, a park the player saved, else those the park `file` schedules (none when it holds
    /// none or they cannot be read). Each stands in its day as it was kept, and one saved playing goes on from there.
    void load_park_fireworks(render::Device* device, ParkScene* scene, const save::SaveFile* file, std::optional<std::span<const particles::Display>> saved);
    /// The displays, each with where it stands in its day, to save.
    std::vector<particles::Display> park_displays_to_save(const ParkFireworks* fireworks);
    void destroy_park_fireworks(render::Device* device, ParkFireworks* fireworks);
    /// Starts display `display` at once, beside any others playing, or again if it plays; false when there is no such
    /// display; `from` later, as a show a saved park was playing, its shots before then are taken as gone off.
    bool start_park_display(ParkScene* scene, usize display, units::Seconds from = { });
    /// Stops every display playing.
    void stop_park_display(ParkScene* scene);
    /// The view of the displays playing from `yaw`: their launchers and the sky their shells burst in; none when no
    /// display plays or none of their launchers stands.
    std::optional<rct3::park::ParkCamera> park_display_view(const ParkScene* scene, f32 yaw);
    /// Where each standing launcher of display `display` fires its first tube from and which way it points now, as
    /// aimed; none when it does not play.
    std::vector<rct3::park::object::PlacedEffect> park_display_tubes(const ParkScene* scene, usize display);
    /// A tick of the park's: tells the player of the displays about to begin, starts those that fall due, ends those playing once their time is up, and tells
    /// the simulation which play, which ended and the shots they fired this tick (simulation::FireworkShow), so guests
    /// watch them the same however the frames fall.
    void tick_park_fireworks(ParkScene* scene);
    /// Moves the displays playing on by `park_time`, firing their shots.
    void update_park_fireworks(ParkScene* scene, units::Seconds park_time);
    /// Draws the beams of the lasers shining into the open pass, seen from `eye`.
    void draw_park_lasers(render::Device* device, ParkScene* scene, glm::mat4 view_projection, glm::vec3 eye);

} // namespace rct3::scene::park
