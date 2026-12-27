// SPDX-License-Identifier: GPL-3.0-or-later
//
// People posed and placed, as one mesh grouped by picture. Each piece is posed by blending the two keys
// of its motion around the person's time; a head carried by bones is posed by its bones' motion, each bone
// hanging from its parent, and its parts move with their bones.
//
// People's pictures are made of sixteen cells, four by four, each the same piece in another colour. A
// mesh's texture coordinates fall in the bottom left cell; the person's colour for the piece (0..15) picks
// the cell, counting along the bottom row first, then up. The head's skin always takes the skin colour.
//
// A person may hold a shape (an umbrella) in their left hand: it stands upright at the point the body's
// left-hand socket reaches in the person's motion, turned with the person. A worker's tool (a broom) goes
// with the socket's turn too, as its track has it.
#pragma once

#include "core/types.hpp"
#include "park/moving_meshes.hpp"
#include "park/object/mesh.hpp"
#include "park/person/models.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace rct3::park::person
{

    /// What one person looks like.
    struct PersonLook
    {
        const PartSet* head = nullptr;
        const PartSet* body = nullptr;
        const PartSet* legs = nullptr;
        bool swimwear = false;            ///< Draw the sets' swimwear pieces and head
        std::array<u8, 3> colours { };    ///< Skin, top and bottom, each 0..15
        std::array<u32, 3> optionals { }; ///< Bit k turns on optional piece k of head, body, legs
    };

    /// One person to draw.
    struct PlacedPerson
    {
        PersonLook look { };
        usize level = 0;                           ///< Of detail, 0 the finest
        i32 motion = 0;                            ///< By number (see person/motions.hpp)
        f32 time = 0;                              ///< Seconds into the motion
        glm::mat4 world { 1.0f };                  ///< Model to park
        const object::ObjectModel* held = nullptr; ///< Held in the left hand, drawn at its finest level in its own picture;
                                                   ///< with no body, lying on its own at `world` (litter on a path)
        const object::ObjectModel* tool = nullptr; ///< Held in the hand as its socket turns, drawn as `held` is
        units::Radians head_turn { };              ///< The head turns about the upright from its motion's pose, to the left
    };

    /// How far a person's texture coordinates move to reach cell `colour`.
    [[nodiscard]] glm::vec2 colour_cell(u8 colour);

    /// The middle of socket piece `socket` (see PieceModel::left_hand) in `person`'s motion, in their own space;
    /// nothing when the motion has no keys.
    [[nodiscard]] std::optional<glm::vec3> socket_point(const PieceModel* socket, const PlacedPerson* person);

    /// Where the left hand of `person` is, in their own space; nothing when their body has no socket for it.
    [[nodiscard]] std::optional<glm::vec3> left_hand(const PersonLibrary* library, const PlacedPerson* person);

    /// How the hand socket of `person` (see PieceModel::left_hand) is placed and turned in their motion, in their
    /// own space; nothing when their body has no socket, or it has no track.
    [[nodiscard]] std::optional<glm::mat4> hand_place(const PersonLibrary* library, const PlacedPerson* person);

    /// How long `person`'s motion lasts, played once through, seconds; 0 when their body has none.
    [[nodiscard]] f32 motion_seconds(const PersonLibrary* library, const PlacedPerson* person);

    /// How fast the walk of `legs` (a legs piece), or its other way of going on foot `motion` (a run, a tired
    /// walk), carries a walker along, in park units for each second of the motion: the speed at which a foot
    /// on the ground slides back beneath them. Played at this pace the feet stay put. Nothing when the piece
    /// has no such motion to measure.
    [[nodiscard]] std::optional<f32> walk_pace(const PieceModel* legs, i32 motion);

    /// The triangles of people gathered for one picture.
    struct PersonRun
    {
        std::vector<GroundVertex> vertices { };
        std::vector<u32> indices { };
    };
    /// Those of every picture, by picture and how it is blended: one picture may be solid in one part and cut
    /// out in another (litter is cut out). Kept by a caller that builds mesh after mesh and passed to each, so
    /// the lists' memory is reused.
    using PersonRuns = std::map<std::pair<std::string, object::PartBlend>, PersonRun, std::less<>>;

    /// The mesh of `people`, gathered in `runs`, which is emptied first. A caller building again and again
    /// hands back an old mesh as `reused`, whose lists' memory the new one takes.
    [[nodiscard]] object::ObjectMesh person_mesh(const PersonLibrary* library, std::span<const PlacedPerson> people, PersonRuns* runs, object::ObjectMesh reused = { });

    /// Groups of people that move together, such as the riders of each car: each group one piece of the
    /// result, in the group's own space, and triangles of the same picture drawn together whatever their
    /// group. `runs` and `gathered` are emptied first; a caller building again and again keeps them, so their
    /// memory is reused, and hands back old meshes as `reused`, like person_mesh.
    [[nodiscard]] MovingMeshes carried_people_meshes(const PersonLibrary* library, std::span<const std::span<const PlacedPerson>> groups, PersonRuns* runs, PersonRuns* gathered, MovingMeshes reused = { });

} // namespace rct3::park::person