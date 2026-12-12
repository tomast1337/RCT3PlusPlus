// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/left_out.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <utility>

namespace rct3::save
{

    namespace
    {
        struct Group
        {
            std::string_view key;
            std::array<std::string_view, 12> parts { }; ///< A class whose name holds one of these is in the group
        };

        // First match wins, so a queue's entertainer is told as a queue and a ride's guests as the ride.
        constexpr std::array kGroups {
            Group { "Rct3pp_LeftOutQueues", { "Queue" } },
            Group { "Rct3pp_LeftOutLitter", { "Litter" } },
            Group { "Rct3pp_LeftOutStaff", { "Handyman", "Mechanic", "SecurityGuard", "Entertainer", "Vendor", "AnimalKeeper", "LifeGuard", "Lifeguard", "ParkInspector", "Staff" } },
            Group { "Rct3pp_LeftOutPools", { "Pool", "ChangingRoom" } },
            Group { "Rct3pp_LeftOutAnimals", { "WildAnimal", "WAS_", "Trough", "AnimalShelter", "Enclosure", "Duck", "Seagull", "Fish" } },
            Group { "Rct3pp_LeftOutShows", { "Firework", "Laser", "Particle", "WaterJet", "JFDisplay", "Show", "Fountain" } },
            Group { "Rct3pp_LeftOutRides", { "Ride", "Track", "SpecialAttraction" } },
            Group { "Rct3pp_LeftOutStalls", { "Stall", "Shop", "CarriedItem" } },
            Group { "Rct3pp_LeftOutGuests", { "Guest", "Person" } },
        };
        constexpr std::string_view kOther = "Rct3pp_LeftOutOther";

        /// A class, or one field of it ("Outer.Inner" when nested, or a list or struct with all its parts), that
        /// a load leaves on purpose. Empty field: the whole class.
        struct Skip
        {
            std::string_view class_name;
            std::string_view field;
            std::string_view reason;
            SkipKind kind = SkipKind::Rebuilt;
        };

        constexpr std::array kSkips {
            Skip { "FlexiColourGroupCache", { }, "a cache of colour groups, made again as the park's objects load" },
            Skip { "GUI2_DatDesc", { }, "the summary and picture the load window shows for the file; a save writes its own", SkipKind::NotNeeded },
            Skip { "GUI2_CurrentDatDesc", { }, "points at the file's load window summary", SkipKind::NotNeeded },
            Skip { "RideParticleManager", { }, "the list of what gives off particles now, made again from the rides, benches and waterfalls" },
            Skip { "PathManager", "TileList", "empty in every save; path pieces are objects of their own" },
            Skip { "GuestInjectionPoint", "\"SceneryItem\"", "points back at the placed item that carries it, read with the item" },
            Skip { "ParkEntranceBehaviour", "\"SceneryItem\"", "points back at the placed item that carries it, read with the item" },
            Skip { "ParkInspectorManager", "ParkInspectorRef", "points at the park's one inspector, read with the staff" },
            Skip { "AIDDatabaseEntry", "ATTRTYPE", "the attraction's kind, which its own game file gives" },
            Skip { "AIDDatabaseEntry", "HaveAddedIAs", "set once the list of show tricks is filled in, which the list itself tells" },
            Skip { "CEDDatabaseEntry", "SymbolName", "a stall extra's name, looked up through the extras stalls sell; the rest list the install" },
            Skip { "PPGDatabaseEntry", "SymbolNameIndex", "where the entry's own name sits in a table of the same names" },
            Skip { "PPGStringTable", { }, "a table of the names the part group entries already hold" },
            Skip { "StaffSettings", "costumeOverlayName", "the staff uniform set, the standard one in every save seen" },
            Skip { "PathTile", "bool", "false in every save seen", SkipKind::NotNeeded },
            Skip { "PathQueue", "bool", "false in every save seen", SkipKind::NotNeeded },
            Skip { "PathGround", "bool", "false in every save seen", SkipKind::NotNeeded },
            Skip { "PathFlying", "bool", "false in every save seen", SkipKind::NotNeeded },
            Skip { "ParkInspectorMessage", { }, "the inspector's old messages left outside the message list, which the original shows nowhere after loading; those in the list load with it", SkipKind::NotNeeded },
            Skip { "WaterableBehaviour", "WaterableState", "set while a handyman is on the way to water the bed, naming none; a dry bed loads dry by its water" },
            Skip { "WaterableBehaviour", "Capacity", "the water a bed holds, which its own game file gives" },
            Skip { "WaterableBehaviour", "ActionPos", "where a handyman stands to water the bed, worked out again from the bed's place" },
            Skip { "TrackedRideInstance", "m_favouriteRideCount", "the guests whose favourite ride it is, counted again from the guests" },
            Skip { "AnimatedRideInstance", "m_favouriteRideCount", "the guests whose favourite ride it is, counted again from the guests" },
            Skip { "TrackedRideInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            Skip { "AnimatedRideInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            Skip { "SpecialAttractionInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            Skip { "StallInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            Skip { "RideCarInstance", "ExplodeDuration", "a thrown car's time left before it blows up; the only cars seen thrown were off pool slides, which go out of sight" },
            Skip { "RideCarInstance", "BounceCount", "a thrown car's landings; the only cars seen thrown were off pool slides, which go out of sight" },
            Skip { "RideCarInstance", "SceneryCollisionCount", "what a thrown car struck; the only cars seen thrown were off pool slides, which go out of sight" },
        };

        // ----- people: guests, staff, their groups and what they leave about -----

        constexpr std::array<std::string_view, 8> kStaffClasses { "Handyman", "Mechanic", "ParkInspector", "Vendor", "SecurityGuard", "Entertainer", "LifeGuard", "AnimalKeeper" };

        enum class Whose : u8
        {
            Everyone,
            Staff,
        };

        /// Fields every person has, guests and staff alike, left from everyone or from staff only.
        struct PersonSkip
        {
            Whose whose = Whose::Everyone;
            std::string_view field;
            std::string_view reason;
            SkipKind kind = SkipKind::Rebuilt;
        };

        constexpr std::array kPersonSkips {
            PersonSkip { Whose::Everyone, "Flags", "the original sets them afresh as a park loads", SkipKind::NotNeeded },
            PersonSkip { Whose::Everyone, "StateToConsole", "a switch false in every save seen", SkipKind::NotNeeded },
            PersonSkip { Whose::Everyone, "CanIgnorePath", "false in every save seen", SkipKind::NotNeeded },
            PersonSkip { Whose::Everyone, "InWater", "whether a swimmer is in the water, taken again from where they stand against the pool's water" },
            PersonSkip { Whose::Everyone, "WaterHeight", "the water level under a swimmer, taken again from the pool; left unset on everyone else" },
            PersonSkip { Whose::Everyone, "PoolWaypointList", "the way a swimmer swims on, chosen again as their swim resumes" },
            PersonSkip { Whose::Everyone, "SwimWanderDir", "where a swimmer drifts, chosen again as their swim resumes" },
            PersonSkip { Whose::Everyone, "SwimWantsDir", "where a swimmer heads, chosen again as their swim resumes" },
            PersonSkip { Whose::Everyone, "SwimStuck", "whether a swimmer's way is blocked, found again as they swim" },
            PersonSkip { Whose::Everyone, "RideQueueOffset", "where across a queue's width they stand, chosen again as the queue is laid out" },
            PersonSkip { Whose::Everyone, "RideSeating", "how they sit or stand on the ride, which the ride's own data gives" },
            PersonSkip { Whose::Everyone, "TargetOnRideReaction", "the move a rider makes next on the ride, chosen again as the ride runs" },
            PersonSkip { Whose::Everyone, "WayPoints", "the points of the way they walk to where they head, found again on the paths" },
            PersonSkip { Whose::Everyone, "TemporaryAlternateWalkingAnimTimer", "time left on a passing walking style, picked again as they walk" },
            PersonSkip { Whose::Everyone, "ParticleSource", "a particle effect on the person, a splash or the like, started again by what they do" },
            PersonSkip { Whose::Staff, "NumRidesDone", "0 for every staff member seen: staff do not ride", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "QueueingTime", "0 for every staff member seen: staff do not queue", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "PerceivedQueueingTime", "0 for every staff member seen: staff do not queue", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "QueueingForceGetOn", "the same for every staff member seen: staff do not queue", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "OnRideTime", "0 for every staff member seen: staff do not ride", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "StationToGetOffAt", "the same for every staff member seen: staff do not ride", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "AttractionEntryIndex", "the same for every staff member seen: staff do not queue", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "VomitStarted", "false for every staff member seen: staff do not ride", SkipKind::NotNeeded },
        };

        constexpr std::array kPeopleSkips {
            Skip { "Guest", "PerceivedQueueingTime", "the wait as felt, shorter than the real one only where a queue entertains; the real wait is kept", SkipKind::NotNeeded },
            Skip { "Guest", "AngryFace", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "Guest", "StatsTimer", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "Guest", "LastThoughtAboutKillingAnimalTime", "never, in every save seen", SkipKind::NotNeeded },
            Skip { "Guest", "VomitStarted", "set once a bout of sickness has left its mess, which loads as litter of its own", SkipKind::NotNeeded },
            Skip { "Guest", "FlockSpeedFactorSmoother", "eases their pace into their group's, which settles again within moments" },
            Skip { "GuestGroup", "UsingPatchedIntensities", "true in every save that has it", SkipKind::NotNeeded },
            Skip { "GuestDemographics", "Pop_", "the same mix of ages and sexes in every save seen", SkipKind::NotNeeded },
            Skip { "GuestDemographics", "Prob_", "the same chances in every save seen", SkipKind::NotNeeded },
            Skip { "ParkInspector", "IncState", "true in every save seen", SkipKind::NotNeeded },
            Skip { "Mechanic", "Jobs.BestEntrance", "which of the ride's entrances they make for, chosen again as they set out" },
            Skip { "Mechanic", "Jobs.RealAttraction", "the same ride as the job's Attraction in every save seen", SkipKind::NotNeeded },
            Skip { "LitterBinBehaviour", "State", "whether a handyman is on the way to empty it, claimed again as handymen choose their work" },
            Skip { "ParkBenchBehaviour", "SeatInfo", "who sits on which seat, taken again from the guests saved sitting" },
            Skip { "Litter", "Velocity", "zero in every save seen", SkipKind::NotNeeded },
        };

        /// Fields of one class sorted out, nested ones named "Outer.Inner".
        struct Sorted
        {
            std::vector<std::string> unread { };
            std::array<std::vector<std::string>, 2> skipped { }; ///< By SkipKind
            LeftOutCount count { };
        };

        /// Sorts the fields of `attributes` into read, skipped and unread, naming them under `prefix` in `out`;
        /// returns whether any was read. `absent`, at the top level only, marks the lists empty in every object,
        /// whose parts the file does not hold.
        bool sort_fields(std::string_view class_name, const std::vector<Attribute>* attributes, const FieldReads* reads, const std::string* prefix, std::optional<const std::vector<bool>&> absent, Sorted* out)
        {
            bool any = false;
            for (usize i = 0; i < attributes->size(); ++i)
            {
                const Attribute& a = (*attributes)[i];
                const std::string name = prefix->empty() ? std::string(a.name) : std::format("{}.{}", *prefix, a.name);
                if (!reads->was_read(a.name))
                {
                    if (const auto skip = skip_reason(class_name, name))
                    {
                        out->skipped[std::to_underlying(skip->kind)].push_back(name);
                        ++out->count.skipped;
                    }
                    else
                    {
                        out->unread.push_back(name);
                        ++out->count.unread;
                    }
                    continue;
                }
                any = true;
                ++out->count.read;
                // A list or struct read may still leave some of its parts. The class table's depth is bounded.
                const bool held = !absent || i >= absent->size() || !(*absent)[i];
                if (a.children.size() > 1 && held)
                    sort_fields(class_name, &a.children, reads, &name, std::nullopt, out);
            }
            return any;
        }

        /// Which top-level attributes of class `index` are lists empty in every one of its objects. Decodes the
        /// objects only when a read list leaves parts unread, since only then can it matter.
        std::vector<bool> empty_lists(const SaveFile* file, u32 index, const FieldReads* reads)
        {
            const std::vector<Attribute>& attributes = file->classes[index].attributes;
            std::vector<bool> empty(attributes.size(), false);
            const auto unread_part = [&](const Attribute& a) { return a.children.size() > 1 && reads->was_read(a.name) && std::ranges::any_of(a.children, [&](const Attribute& c) { return !reads->was_read(c.name); }); };
            usize open = 0;
            for (usize i = 0; i < attributes.size(); ++i)
                if (unread_part(attributes[i]))
                {
                    empty[i] = true;
                    ++open;
                }
            for (const Object& o : file->objects)
            {
                if (open == 0)
                    break;
                if (o.class_index != index)
                    continue;
                const auto decoded = decode_object(file, &o);
                if (!decoded)
                    continue;
                const std::span<const Value> values = decoded->fields.items();
                for (usize i = 0; i < empty.size() && i < values.size(); ++i)
                    if (empty[i] && !(values[i].kind() == ValueKind::List && values[i].items().empty()))
                    {
                        empty[i] = false;
                        --open;
                    }
            }
            return empty;
        }
    } // namespace

    LeftOut left_out(const SaveFile* file, const FieldReads* reads)
    {
        std::vector<usize> objects(file->classes.size());
        for (const Object& o : file->objects)
            if (o.class_index < objects.size())
                ++objects[o.class_index];
        LeftOut out;
        std::array<std::vector<LeftOnPurpose>, 2> on_purpose;
        for (usize i = 0; i < file->classes.size(); ++i)
        {
            const Class& c = file->classes[i];
            if (objects[i] == 0 || c.attributes.empty())
                continue;
            Sorted sorted;
            const std::string no_prefix;
            const std::vector<bool> absent = empty_lists(file, static_cast<u32>(i), reads);
            const bool any = sort_fields(c.name, &c.attributes, reads, &no_prefix, absent, &sorted);
            const LeftOutCount& fields = sorted.count;
            out.totals.fields.unread += fields.unread;
            out.totals.fields.skipped += fields.skipped;
            out.totals.fields.read += fields.read;
            for (usize k = 0; k < sorted.skipped.size(); ++k)
                if (!sorted.skipped[k].empty())
                    on_purpose[k].push_back({ .name = c.name, .kind = static_cast<SkipKind>(k), .fields = std::move(sorted.skipped[k]) });
            if (fields.unread > 0)
            {
                ++out.totals.classes.unread;
                out.classes.push_back({ .name = c.name, .objects = objects[i], .fields = std::move(sorted.unread), .untouched = !any });
            }
            else if (fields.skipped > 0)
                ++out.totals.classes.skipped;
            else
                ++out.totals.classes.read;
        }
        for (auto& kind : on_purpose)
            std::ranges::move(kind, std::back_inserter(out.on_purpose));
        return out;
    }

    std::optional<SkipReason> skip_reason(std::string_view class_name, std::string_view field) noexcept
    {
        const auto names = [&](std::string_view f) { return f.empty() || field == f || (field.starts_with(f) && field.substr(f.size()).starts_with('.')); };
        for (const Skip& s : kSkips)
            if (s.class_name == class_name && names(s.field))
                return SkipReason { .kind = s.kind, .why = s.reason };
        for (const Skip& s : kPeopleSkips)
            if (s.class_name == class_name && (names(s.field) || (s.field.ends_with('_') && field.starts_with(s.field))))
                return SkipReason { .kind = s.kind, .why = s.reason };
        const bool staff = std::ranges::contains(kStaffClasses, class_name);
        if (staff || class_name == "Guest")
            for (const PersonSkip& s : kPersonSkips)
                if ((staff || s.whose == Whose::Everyone) && names(s.field))
                    return SkipReason { .kind = s.kind, .why = s.reason };
        return std::nullopt;
    }

    std::string_view left_out_group(std::string_view class_name) noexcept
    {
        for (const Group& g : kGroups)
            if (std::ranges::any_of(g.parts, [&](std::string_view part) { return !part.empty() && class_name.contains(part); }))
                return g.key;
        return kOther;
    }

    std::vector<std::string_view> left_out_groups(const std::vector<LeftOutClass>* classes)
    {
        std::vector<std::string_view> out;
        for (const Group& g : kGroups)
            if (std::ranges::any_of(*classes, [&](const LeftOutClass& c) { return left_out_group(c.name) == g.key; }))
                out.push_back(g.key);
        if (std::ranges::any_of(*classes, [](const LeftOutClass& c) { return left_out_group(c.name) == kOther; }))
            out.push_back(kOther);
        return out;
    }

} // namespace rct3::save
