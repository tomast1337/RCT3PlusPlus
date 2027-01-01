// SPDX-License-Identifier: GPL-3.0-or-later
//
// Everything a player can ask of the park, as one value: a small struct per kind, which names what it changes by
// ids that stay while the park's lists change. The interface turns input into actions and queues them (queue.hpp);
// only applying them changes the park.
#pragma once

#include "simulation/actions/attraction_state.hpp"
#include "simulation/actions/attractions.hpp"
#include "simulation/actions/developer.hpp"
#include "simulation/actions/guests.hpp"
#include "simulation/actions/item_setup.hpp"
#include "simulation/actions/looks.hpp"
#include "simulation/actions/park_management.hpp"
#include "simulation/actions/paths.hpp"
#include "simulation/actions/patrol.hpp"
#include "simulation/actions/play.hpp"
#include "simulation/actions/pools.hpp"
#include "simulation/actions/ride_settings.hpp"
#include "simulation/actions/scenery.hpp"
#include "simulation/actions/staff.hpp"
#include "simulation/actions/stall_settings.hpp"
#include "simulation/actions/terrain.hpp"
#include "simulation/actions/track.hpp"
#include "simulation/actions/trains.hpp"
#include "simulation/actions/world.hpp"
#include "simulation/actions/zoo.hpp"

#include <variant>

namespace rct3::simulation::actions
{

    using Action = std::variant<
        LoanStep, SetLoan, SetEntranceFee, OpenPark, SetResearchBudget, FocusResearch, SetResearchPriority, StartCampaign, SetSpeed, TogglePause, SetDayMode, ChangeRide, CallMechanic, RenameAttraction, EditShow, SetRideSpeed, SetRideMusic, ChangeStall, SetAttractionState, HireStaff, FireStaff, ChangeStaff, PaintObject, PaintAttraction, SetRideFence, SetRideDoors, SetTrains, SetCarKind, PlaceScenery, PlaceStructure, MoveScenery, RemoveScenery, TakeBackScenery, ShapeGround, PaintGround, BuyLand, PourWater,
        RemoveLake, MakeWaterfall, RemoveWaterfalls, LayPath, PaintPaths, RemovePaths,
        // Developer tools, host only in a shared park
        UseDeveloperTool, SetParkValues,
        // Attractions built and pulled down
        PlaceAttraction, PlaceRideDoor, DemolishAttraction,
        // Tracked rides built
        NewTrackedRide, LayTrackPiece, CompleteTrack, LayDesign, RemoveTrackPiece, NewTrackStretch, BuildOnTrackEnd, SetArmAngles, SetTrackSplit,
        // Pools
        LayPool, TakeUpPool, PutPoolExtra, RemovePoolRoom, SellPoolComplex, ChangePoolComplex,
        // Zoo
        BuyAnimal, Enclose, SellAnimal, ReleaseAnimal, TranquiliseAnimal, OpenCrate, RenameAnimal, CallKeeper, FeedAnimals, PickUp, SetDown, PlaceToy, RemoveToy, SetAdoptionFee, SetFenceInspection, CallFenceMechanic,
        // Staff patrols, guests and what the park offers them
        PaintPatrol, CopyPatrol, ChangeGuest, UseNameCheat, SetPassportRules, ReplaceBrokenItems, ShowQueueSigns, PopBalloon,
        // Developer tools again
        CloseGate, EditGuest,
        // Photo spots and loudspeakers
        SetUpItem,
        // Billboards
        ShowAdvert>;

    /// Whether `action` can be done in `world` as it is now, and what it costs.
    [[nodiscard]] Outcome check(const World* world, const Action* action);

    /// Checks `action` and, when it can be done, does it. A refused action changes nothing.
    Outcome apply(World* world, const Action* action);

} // namespace rct3::simulation::actions
