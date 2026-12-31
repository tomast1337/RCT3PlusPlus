// SPDX-License-Identifier: GPL-3.0-or-later
//
// The effects a display's shots fire besides fireworks: lasers and water jets. Each is a description with a few
// settings and timelines, kept the same way in three places: in its own file in the install or the player's
// folders (a laser file, a water jet file), and in a park beside each laser or water jet shot of its displays. A
// laser may draw pictures; a laser drawing file holds one picture alone. All are save containers
// (save/save_file.hpp).
//
// The loose files of a firework display sit beside the game's archives, in the install and in the player's own
// folders:
//   .frw  a firework or other particle effect          particles/effect.hpp
//   .fwd  a display: launchers, shots and music        particles/display.hpp
//   .las  a laser effect                               here
//   .wjt  a water jet effect                           here
//   .lwr  a laser drawing, one picture a laser traces  here
// All five are the save container parks use: a class table that names every field, then the objects. Laser and
// water jet files start with the full 80-byte header and end with its checksum; laser drawing files start with the
// short 64-byte form of the header; display files have no header. The class table of a drawing file lists far more
// classes than it uses, as a park's would, but it holds one object. The readers find their object by its class
// name, not by its place in the file, and read fields by name, so a field missing from a file takes a default.
//
// A timeline is a few control points, each a time in seconds and a value, held in no particular order; here it
// becomes a curve over the effect's time, 0 at its start and 1 at its end. It is an object of class Blender:
//   FixedPts           array    slots for control points, each a reference to a value object (BlenderElement)
//                               and a time in seconds (PointTime)
//   NumPts             int32    how many of the slots are control points, counting from the first
//   MaxTime            float32  the timeline's length in seconds; the effect's own duration in every file we have
//   DurationTransform  bool     whether the points move with the duration when the player changes it in the
//                               designer
// Every shipped file has 20 slots; those past the count hold leftovers (a repeated reference and a filler time)
// and are not points. The points are kept in the order they were added, not in time order (a rotation timeline
// reading 0.5 s, 6 s, 3 s is valid), so the reader sorts them. A value object is FloatBlenderElement (Float,
// float32) or ColourBlenderElement (Colour, int32). A colour packs opacity, red, green and blue, one byte each from
// the highest byte down: bytes 0x80, 0xFF, 0x40, 0x00 make an orange at half opacity. Between points the value
// runs straight from one to the next; before the first and after the last it holds.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "particles/effect.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rct3::save
{
    struct SaveFile;
    class ObjectIndex;
} // namespace rct3::save

namespace rct3::particles
{

    /// A water jet: how its stream changes over its time. Its curves run over that time, 0 at the start to 1 at
    /// the end. Read from one object of class WaterJetDesc or WaterJetBaseDesc:
    ///   Name                  string     name
    ///   Duration              float32    seconds
    ///   Type                  int32      1 in every file we have; not read
    ///   PressureBlender       reference  pressure; the shipped jets go up to about 17 meters a second
    ///   ElevationBlender      reference  elevation; a jet that swings from side to side runs from below 0 to above
    ///   DiameterDeltaBlender  reference  widening
    ///   ColourBlender         reference  colour
    struct JetPattern
    {
        std::string name { };
        f32 seconds = 0;
        Curve pressure { };              ///< The speed the water leaves at, meters a second
        Curve elevation { };             ///< Lean from straight up, radians, toward the launcher's front
        Curve widening { };              ///< What the stream's width is multiplied by each second it flies
        std::array<Curve, 4> colour { }; ///< Red, green, blue and opacity, 0 to 1
    };

    /// How a laser's beams look.
    enum class LaserLook : u8
    {
        Cone = 0,    ///< Beams spread round a cone
        Plane = 1,   ///< Beams fanned out flat
        Drawing = 2, ///< One beam tracing its drawings
    };

    /// A point of a drawing, one slot of the drawing's DragPoints (X and Y, float32) with its SolidConnection.
    struct LaserPoint
    {
        glm::vec2 at { 0.0f }; ///< On the drawing pad, which runs about 0 to 32 across and 0 to 24 down
        bool lit = false;      ///< The beam shines on the way here from the point before; off, it jumps there dark, which is how a drawing lifts the pen
    };

    /// A picture a laser draws, traced point after point, each point taking the same share of its time however far
    /// apart the points are, the pen running straight from one to the next. Read from one LaserWritingLetter:
    ///   DragPoints           array          slots for points
    ///   NumPts               int32          how many of the slots are points, counting from the first
    ///   SolidConnection      array of bool  one per slot, `LaserPoint::lit`
    ///   Duration             float32        seconds
    ///   SimplificationConst  int32          a setting of the drawing pad; 1 in every file we have
    ///   Preview              image          a small picture of the drawing for the game's lists; not read
    /// The shipped drawings fill 1022 slots and use several hundred of them. The first point of every drawing is a
    /// jump.
    struct LaserDrawing
    {
        f32 seconds = 0; ///< One trace of it
        std::vector<LaserPoint> points { };
    };

    /// Read from one object of class LaserDesc or LaserBaseDesc (the two have the same fields):
    ///   Name              string     name
    ///   Duration          float32    seconds
    ///   RenderType        int32      look
    ///   NumBeams          int32      beams; the shipped lasers use 1 to 50, more than 256 are read as 256
    ///   Power             float32    power; 20 to 500 in the shipped lasers, the short ones broad or many-beamed
    ///   TrailDuration     float32    trail_seconds
    ///   ImageSpread       float32    drawing_scale, the angle the pad's width of 32 spans; 10 in every shipped laser
    ///   ColourBlender     reference  colour
    ///   ElevationBlender  reference  elevation
    ///   RotVelBlender     reference  spin
    ///   SpreadBlender     reference  width
    ///   LaserWord         reference  drawings, a LaserWritingWord
    ///   DoCentre          int32      centred; only in a laser kept in a park
    /// A LaserWritingWord holds Letters, an array of references to LaserWritingLetter objects, one per drawing, and
    /// LetterNames, an array of strings beside them (empty in the shipped files). Lasers that draw nothing still have
    /// a word with no letters.
    ///
    /// A drawing laser traces its drawings once from the start of its run (see `laser_pen`). Its beam is turned off
    /// the launcher's tube toward the pen by an angle that grows with the pen's distance from the first point (or the
    /// middle, centred), scaled by `drawing_scale`; elevation and spin are not used. The picture shows where the beam
    /// lands, up to `power` meters away: the beam leaves a spot of light there that fades over a few seconds, so the
    /// whole picture is seen at once while the beam goes over it. A drawing thrown at the open sky leaves no picture.
    struct Laser
    {
        std::string name { };
        f32 seconds = 0;
        LaserLook look = LaserLook::Cone;
        i32 beams = 1;
        f32 power = 0;                   ///< Read as how far the beams reach, meters
        f32 trail_seconds = 0;           ///< How long a moving beam leaves a glow behind it
        f32 drawing_scale = 0;           ///< The angle the drawing pad's width is thrown across, degrees
        bool centred = false;            ///< Its drawings thrown round the middle of the box round their points; else round their first point
        std::array<Curve, 4> colour { }; ///< Red, green, blue and opacity, 0 to 1
        /// Radians up from level, the plane across the launcher's tube; the shipped values stay between 0 and just
        /// under a quarter turn. Measured from level, not from the tube: shipped cones of many beams spin fast at 0,
        /// which would otherwise put every beam in one line up the tube.
        Curve elevation { };
        Curve spin { };  ///< Turns round its base, radians a second; below 0 the other way
        Curve width { }; ///< How wide each beam spreads: about 1 for a thin beam, up to about 1.6 for a broad searchlight
        std::vector<LaserDrawing> drawings { };
    };

    /// How far round laser `laser` has turned `seconds` into its run, radians: its spin summed over that time.
    [[nodiscard]] f32 laser_turn(const Laser* laser, f32 seconds) noexcept;
    /// Where the pen of drawing laser `laser` is `seconds` into its run, on the drawing pad measured from where the
    /// pictures are thrown round, and whether it shines. The drawings are traced once from the run's start, one after
    /// another, each starting where the one before left off; past their end the pen stays there, dark.
    [[nodiscard]] LaserPoint laser_pen(const Laser* laser, f32 seconds);
    /// The ways the beams of a laser point `seconds` into its run, as unit vectors in its tube's frame: y along the
    /// tube, z its front. A cone's beams stand evenly round the tube at its elevation; a fan's lie in one plane
    /// through the tube, from its elevation on one side over to the same on the other. Both turn round the tube as the
    /// laser spins. A drawing laser has one beam, turned off the tube toward its pen by the drawing's scale (pad
    /// across toward x, pad down toward z), while the pen shines. Replaces what `ways` held.
    void laser_beams(const Laser* laser, f32 seconds, std::vector<glm::vec3>* ways);

    enum class ShowEffectError : u8
    {
        Container, ///< Not a readable save container
        NoEffect,  ///< It holds no description of the kind asked for
        BadObject, ///< An object of it could not be decoded
    };

    [[nodiscard]] const char* to_string(ShowEffectError e) noexcept;

    /// The water jet a water jet file describes.
    [[nodiscard]] std::expected<JetPattern, ShowEffectError> read_water_jet(std::span<const std::byte> data);
    /// The laser a laser file describes, with its drawings.
    [[nodiscard]] std::expected<Laser, ShowEffectError> read_laser(std::span<const std::byte> data);
    /// The drawing in a laser drawing file.
    [[nodiscard]] std::expected<LaserDrawing, ShowEffectError> read_laser_drawing(std::span<const std::byte> data);

    /// `jet` as a water jet file, laid out as the shipped ones are: each timeline in 20 slots, or as many as it has
    /// points, and Type 1. Writing and reading a file again gives back the same jet.
    [[nodiscard]] std::expected<std::vector<std::byte>, ShowEffectError> write_water_jet(const JetPattern* jet);
    /// `laser` as a laser file, with its drawings; a colour timeline gets a point wherever any of its channels has
    /// one. Its timelines move with its duration in the designer.
    [[nodiscard]] std::expected<std::vector<std::byte>, ShowEffectError> write_laser(const Laser* laser);
    /// `drawing` as a laser drawing file: its points in 1022 slots, or as many as it has, and a blank preview.
    [[nodiscard]] std::expected<std::vector<std::byte>, ShowEffectError> write_laser_drawing(const LaserDrawing* drawing);

    /// The water jet object `id` of `file` describes, as a park keeps one for a shot; none when it is no water jet.
    [[nodiscard]] std::optional<JetPattern> water_jet_in(const save::SaveFile* file, const save::ObjectIndex* index, u64 id);
    /// The laser object `id` of `file` describes; none when it is no laser.
    [[nodiscard]] std::optional<Laser> laser_in(const save::SaveFile* file, const save::ObjectIndex* index, u64 id);

} // namespace rct3::particles
