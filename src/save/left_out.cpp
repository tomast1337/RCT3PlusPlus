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
            Skip { "ParkInspectorMessage", { }, "the inspector's old messages left outside the message list: no object in the file points at them, the inspector's window has no list of them and the original shows them nowhere after loading; those in the list load with it", SkipKind::NotNeeded },
            Skip { "WaterableBehaviour", "WaterableState", "set while a handyman is on the way to water the bed, naming none; a dry bed loads dry by its water" },
            Skip { "WaterableBehaviour", "Capacity", "the water a bed holds, which its own game file gives" },
            Skip { "WaterableBehaviour", "ActionPos", "where a handyman stands to water the bed, worked out again from the bed's place" },
            Skip { "TrackedRideInstance", "m_favouriteRideCount", "the guests whose favourite ride it is, counted again from the guests" },
            Skip { "AnimatedRideInstance", "m_favouriteRideCount", "the guests whose favourite ride it is, counted again from the guests" },
            Skip { "TrackedRideInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            Skip { "AnimatedRideInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            Skip { "SpecialAttractionInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            Skip { "StallInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so" },
            // Rides, their trains, cars, track and riders, and the stalls and other attractions.
            Skip { "TrackedRideInstance", "Prototype", "false in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "Prototype", "false in every save seen", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "Prototype", "false in every save seen", SkipKind::NotNeeded },
            Skip { "StallInstance", "Prototype", "false in every save seen", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "Prototype", "false in every save seen", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "SavedWithExeVersion", "which edition of the game wrote the file; rct3++ reads what either wrote", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "SavedWithExeVersion", "which edition of the game wrote the file; rct3++ reads what either wrote", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "SavedWithExeVersion", "which edition of the game wrote the file; rct3++ reads what either wrote", SkipKind::NotNeeded },
            Skip { "StallInstance", "SavedWithExeVersion", "which edition of the game wrote the file; rct3++ reads what either wrote", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "SavedWithExeVersion", "which edition of the game wrote the file; rct3++ reads what either wrote", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "TimeSinceCycle", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "TimeSinceCycle", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "TimeSinceCycle", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "StallInstance", "TimeSinceCycle", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "TimeSinceCycle", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "ThoughtsAbout.About", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "ThoughtsAbout.Thought", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "ThoughtsAbout.About", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "ThoughtsAbout.Thought", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "ThoughtsAbout.About", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "ThoughtsAbout.Thought", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "StallInstance", "ThoughtsAbout.About", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "StallInstance", "ThoughtsAbout.Thought", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "ThoughtsAbout.About", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "ThoughtsAbout.Thought", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "ThoughtsAbout.Time", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "ThoughtsAbout.Time", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "ThoughtsAbout.Time", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "StallInstance", "ThoughtsAbout.Time", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "ThoughtsAbout.Time", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "ThoughtsAbout.Variant", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "ThoughtsAbout.Variant", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "ThoughtsAbout.Variant", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "StallInstance", "ThoughtsAbout.Variant", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "ThoughtsAbout.Variant", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "TimeSinceLastBreakdownHandle", "a timer between looks at a broken attraction, under a minute; it starts again on load", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "TimeSinceLastBreakdownHandle", "a timer between looks at a broken attraction, under a minute; it starts again on load", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "TimeSinceLastBreakdownHandle", "a timer between looks at a broken attraction, under a minute; it starts again on load", SkipKind::NotNeeded },
            Skip { "StallInstance", "TimeSinceLastBreakdownHandle", "a timer between looks at a broken attraction, under a minute; it starts again on load", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "TimeSinceLastBreakdownHandle", "a timer between looks at a broken attraction, under a minute; it starts again on load", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "TimeSinceLastBreakdownRemind", "time since the last still-broken reminder; rct3++ times its own reminders, so after a load the next may come a little later", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "TimeSinceLastBreakdownRemind", "time since the last still-broken reminder; rct3++ times its own reminders, so after a load the next may come a little later", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "TimeSinceLastBreakdownRemind", "time since the last still-broken reminder; rct3++ times its own reminders, so after a load the next may come a little later", SkipKind::NotNeeded },
            Skip { "StallInstance", "TimeSinceLastBreakdownRemind", "time since the last still-broken reminder; rct3++ times its own reminders, so after a load the next may come a little later", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "TimeSinceLastBreakdownRemind", "time since the last still-broken reminder; rct3++ times its own reminders, so after a load the next may come a little later", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so", SkipKind::Rebuilt },
            Skip { "TrackedRideInstance", "m_checkBreakdownUpdateTime", "a timer between breakdown rolls, a few seconds; it starts again on load", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "m_checkBreakdownUpdateTime", "a timer between breakdown rolls, a few seconds; it starts again on load", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "m_updateDownTimeCounter", "how far into the current downtime window, of 20 checks; the windows already closed are read, the open one starts again", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "m_updateDownTimeCounter", "how far into the current downtime window, of 20 checks; the windows already closed are read, the open one starts again", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "MechanicInfo", "points at the first station, the same object the station list gives, or at an object many attractions share", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "MechanicInfo", "points at the first station, the same object the station list gives, or at an object many attractions share", SkipKind::Rebuilt },
            Skip { "StallInstance", "MechanicInfo", "points at an object many attractions share, nothing of its own", SkipKind::NotNeeded },
            Skip { "SpecialAttractionInstance", "MechanicInfo", "points at an object many attractions share, nothing of its own", SkipKind::NotNeeded },
            Skip { "ViewingGalleryInstance", "MechanicInfo", "points at an object many attractions share, nothing of its own", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "Entrance", "a copy of the first station's, read from the station list", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "Entrance", "a copy of the first station's, read from the station list", SkipKind::Rebuilt },
            Skip { "TrackedRideInstance", "Exit", "a copy of the first station's, read from the station list", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "Exit", "a copy of the first station's, read from the station list", SkipKind::Rebuilt },
            Skip { "TrackedRideInstance", "Queue", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "Queue", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "QueueLine", "a copy of the first station's, read from the station list", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "QueueLine", "a copy of the first station's, read from the station list", SkipKind::Rebuilt },
            Skip { "TrackedRideInstance", "EntranceTimeRemaining", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "EntranceTimeRemaining", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "ExitTimeRemaining", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "ExitTimeRemaining", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "m_queueTimeSecs", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "m_queueTimeSecs", "an older layout's, 0 or empty on nearly every ride; the stations' own are read", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideStations.Entrance", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideStations.Entrance", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideStations.Exit", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideStations.Exit", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideStations.Queue", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideStations.Queue", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideStations.QueueLine", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideStations.QueueLine", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideStations.EntranceTimeRemaining", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideStations.EntranceTimeRemaining", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideStations.ExitTimeRemaining", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideStations.ExitTimeRemaining", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideStations.m_queueTimeSecs", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideStations.m_queueTimeSecs", "read whenever the list holds any; newer parks keep their stations in an object of their own and leave this list empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideAssessmentResults.AssessmentRatings", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideAssessmentResults.AssessmentRatings", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideAssessmentResults.AssessmentReliability", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideAssessmentResults.AssessmentReliability", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideAssessmentResults.AssessmentUnderCover", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideAssessmentResults.AssessmentUnderCover", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideAssessmentResults.AssessmentValue", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "RideAssessmentResults.AssessmentValue", "read while the assessment is valid; left where it is not", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "TrainingLevel", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "TrainingLevel", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "AnimsToReplace", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "LoadingState", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "LoadingStep", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "StartedLoadingStep", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "NumUnloadingSteps", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "AnimatedRideInstance", "AnimStates", "its model's animations, played again from where its cycle is", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "RideAnimationCounts", "its model's animations, played again from where its cycle is", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "RideAnimations", "its model's animations, played again from where its cycle is", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "RideSectionStates", "its model's animations, played again from where its cycle is", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "RideSectionTimes", "its model's animations, played again from where its cycle is", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "SectionAgeTypes", "its model's animations, played again from where its cycle is", SkipKind::Rebuilt },
            Skip { "AnimatedRideInstance", "ShowController", "points at the show put on it, which names its ride and is read with the shows", SkipKind::Rebuilt },
            Skip { "TrackedRideInstance", "AdvanceTimeRemainder", "time left over from the last fixed step, under a hundredth of a second", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "FreeSeatTimer", "-1 in every save seen but one", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "OffTrackNoRouteBackToStationAllowMessage", "true in every save seen", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "OperatingParametersInitialised", "true in every save seen", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "PeopleOnTrain", "counted again from the riders put back on its trains", SkipKind::Rebuilt },
            Skip { "TrackedRideInstance", "RideSeats.TrainCarNo", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideSeats.TrainCarSeatNo", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "RideSeats.TrainNo", "read whenever the list holds any; left only where every such list is empty", SkipKind::NotNeeded },
            Skip { "TrackedRideInstance", "TrackedRideStats", "the lap under way's running sums and test state; that lap began before the park was kept, so it is left unmeasured and the next whole one measured, the last lap's results and graphs being read", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "ChainSpeedLimited", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "ChainState", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "ChainStateTimer", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "DoneWaitAtTop", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "LaunchForce", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "LaunchSpeed", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "LaunchSpeedAndForceValid", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "WaitingForTrainState", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "WaitingToGoAtWhichBlockSection", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "StoppedBeforeEndOfStation", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "CableLiftTrain", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "WhichCableLiftDisengaging", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "ThrillLiftTrainWhichThrillLift", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "WhichTrainOnThrillLift", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "StateTrackPiece", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "LapStateDistance", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "ReachedStart", "its chain, launch, lift and block waits, worked out again each step from where it stands on its track", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "SortIndex", "the trains in order round the track, from where each stands", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "TrackSegment", "the segment of its track it is on, from where it stands", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "OffTrackAngularVel", "a boat's turn, lean and pitch on open water, steered again each step from where it is and its next mark", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "OffTrackAngularDiff", "a boat's turn, lean and pitch on open water, steered again each step from where it is and its next mark", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "OffTrackTiltAngle", "a boat's turn, lean and pitch on open water, steered again each step from where it is and its next mark", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "OffTrackPitchAngle", "a boat's turn, lean and pitch on open water, steered again each step from where it is and its next mark", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "OffTrackPosition", "leftovers on a train not out on open water; read for a boat that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "OffTrackOrient", "leftovers on a train not out on open water; read for a boat that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "OffTrackWayPoint", "leftovers on a train not out on open water; read for a boat that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "OffTrackWayPointTime", "leftovers on a train not out on open water; read for a boat that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "OffTrackDestinationBackOnTrack", "leftovers on a train not out on open water; read for a boat that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "OffTrackFirstWayPoint", "whether a boat's first mark out of the dock is still to be picked; a boat loaded out on the water has its marks", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.TopSpeed", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.Accel", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.Decel", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.LanePosition", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.LaneState", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.LaneChangeProbability", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.ApexProbability", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.SlowOnCornerFactor", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.DecidedWantLeftOnRaceOver", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.WantLeftOnRaceOver", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.SlowOnCornerTimer", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.StationaryTimer", "leftovers on a train not racing; read for a kart that races", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "Racing.TrackPiece", "the piece a racing kart's front is on, the same as its front piece on every racing kart seen", SkipKind::Rebuilt },
            Skip { "RideTrainInstance", "WideWater.CarRadius", "leftovers on a train not on wide water; read for one that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "WideWater.ExternalLanePos", "leftovers on a train not on wide water; read for one that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "WideWater.LaneOffset", "leftovers on a train not on wide water; read for one that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "WideWater.LaneVel", "leftovers on a train not on wide water; read for one that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "WideWater.SpinTimer", "leftovers on a train not on wide water; read for one that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "WideWater.SpinTorque", "leftovers on a train not on wide water; read for one that is", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "OffTrackNotOnWaterTime", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "AccelThrill", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "SpeedThrill", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "DropIntoOblivionThrill", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "NegGThrill", "the run under way's sums of what its riders felt, 0 in nearly every save; the riders' moods carry the rest", SkipKind::NotNeeded },
            Skip { "RideTrainInstance", "NegGVomitism", "the run under way's sums of what its riders felt, 0 in nearly every save; the riders' moods carry the rest", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "Or", "a thrown car is turned as the track turned it where it left it", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "LARState", "how far the car leans into its turn, set again every step from how fast it turns", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "SceneryCollisionCount", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "ActiveRideCamPoint", "the on-ride camera's scratch, set again when the camera rides along", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "GotRideCamPos", "the on-ride camera's scratch, set again when the camera rides along", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "HasFollowCam", "the on-ride camera's scratch, set again when the camera rides along", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "RideCamOffset", "the on-ride camera's scratch, set again when the camera rides along", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "RideCamOrient", "the on-ride camera's scratch, set again when the camera rides along", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "RideCamPos", "the on-ride camera's scratch, set again when the camera rides along", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "CurrentDoorAnim", "its doors', restraints' and arms' animation, played again from its train's place and phase", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "CurrentMainAnim", "its doors', restraints' and arms' animation, played again from its train's place and phase", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "CurrentRestrainAnim", "its doors', restraints' and arms' animation, played again from its train's place and phase", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "TurningAnimFactor", "its doors', restraints' and arms' animation, played again from its train's place and phase", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "RobotArmJoints", "its doors', restraints' and arms' animation, played again from its train's place and phase", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "FrontWheelsOnAltSplines", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "FrontWheelsOnAltSplinesSpeedFactor", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "RearWheelsOnAltSplines", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "RearWheelsOnAltSplinesSpeedFactor", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "FrontWheelsOnSpeedSplinesSpeedFactor", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "RearWheelsOnSpeedSplinesSpeedFactor", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "OnSpeedSplines", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "OnSpeedSplinesSpeedFactor", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "m_frontWheelsOnSpeedSplines", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "m_rearWheelsOnSpeedSplines", "which of the track's lines its wheels run on, from its place on the track", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "Stats", "its motion as measured over the last step, measured again as it moves; its place and speed are read", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "CAState", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "DumpingWater", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "IsSwingPart", "false in every save seen", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "SwingPartIndex", "-1 in every save seen", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "CollisionRadius", "the car's size for crashes, which its model gives", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "RideCarInstance", "points back at the car itself", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "RideCarSpinSwingPart", "its swinging or spinning part, which follows the car", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "SpinSwingParts", "its swinging or spinning parts, which follow the car", SkipKind::Rebuilt },
            Skip { "RideCarInstance", "WildAnimalAnimBlendFactor", "an animal-shaped car's walk and idle animation clock, started again on load", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "WildAnimalCountDownToPlayIdle", "an animal-shaped car's walk and idle animation clock, started again on load", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "WildAnimalCurrentAnim", "an animal-shaped car's walk and idle animation clock, started again on load", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "WildAnimalIsWalking", "an animal-shaped car's walk and idle animation clock, started again on load", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "WildAnimalPrevAnim", "an animal-shaped car's walk and idle animation clock, started again on load", SkipKind::NotNeeded },
            Skip { "RideCarInstance", "WildAnimalTurnFlexPrevF", "an animal-shaped car's walk and idle animation clock, started again on load", SkipKind::NotNeeded },
            Skip { "RideCarSwingingPart", { }, "a car's swinging or spinning part, swung or spun again from its car's motion; thrown off with the car whole, seen only on pool slides, whose boats go out of sight", SkipKind::Rebuilt },
            Skip { "RideCarSpinningPart", { }, "a car's swinging or spinning part, swung or spun again from its car's motion; thrown off with the car whole, seen only on pool slides, whose boats go out of sight", SkipKind::Rebuilt },
            Skip { "AnimatedRideEntry", { }, "a ride's or car's particle sources, made again from the ride by its kind", SkipKind::Rebuilt },
            Skip { "RideCarEntry", { }, "a ride's or car's particle sources, made again from the ride by its kind", SkipKind::Rebuilt },
            Skip { "Track", "FlippedTrackSections", "false in every save seen", SkipKind::NotNeeded },
            Skip { "Track", "IsCircuit", "worked out again from the chain of pieces", SkipKind::Rebuilt },
            Skip { "Track", "Track", "empty in every save seen", SkipKind::NotNeeded },
            Skip { "TrackPiece", "AnimToPlayOnNextFrame", "-1 in every save seen", SkipKind::NotNeeded },
            Skip { "TrackPiece", "CarTransformBone", "-1 in every save seen", SkipKind::NotNeeded },
            Skip { "TrackPiece", "SpinLockAngle", "-1 in every save seen", SkipKind::NotNeeded },
            Skip { "TrackPiece", "CurrentAnim", "where a moving piece's animation is, started again from rest", SkipKind::NotNeeded },
            Skip { "TrackPiece", "CurrentAnimIndex", "where a moving piece's animation is, started again from rest", SkipKind::NotNeeded },
            Skip { "TrackPiece", "CurrentAnimTime", "where a moving piece's animation is, started again from rest", SkipKind::NotNeeded },
            Skip { "TrackPiece", "TargetAnimState", "where a moving piece's animation is, started again from rest", SkipKind::NotNeeded },
            Skip { "TrackPiece", "FirstAdvance", "where a moving piece's animation is, started again from rest", SkipKind::NotNeeded },
            Skip { "TrackPiece", "HoldingTrain", "the train held on the piece, found again from where the trains stand", SkipKind::Rebuilt },
            Skip { "TrackPiece", "Owner", "points back at its track", SkipKind::Rebuilt },
            Skip { "TrackPiece", "m_carTransformAtRestInverse", "a matrix made from the piece's car mount", SkipKind::Rebuilt },
            Skip { "TrackPiece", "RobotArmUerAngles", "where set, the same as the piece's arm angles on every piece seen; leftovers where not", SkipKind::Rebuilt },
            Skip { "TrackPiece", "RobotArmAngles.Angles", "leftovers on a piece whose arm angles are not set; read where they are", SkipKind::NotNeeded },
            Skip { "TrackPlatformPiece", "Owner", "points back at its track", SkipKind::Rebuilt },
            Skip { "TrackPlatformPiece", "SIDDatabaseEntry", "its look, from its ride's platform style", SkipKind::Rebuilt },
            Skip { "TrackPlatformPiece", "SceneryItem", "its placed item, the piece's own place giving where it stands", SkipKind::Rebuilt },
            Skip { "TrackSegment", "Track", "points back at its track", SkipKind::Rebuilt },
            Skip { "TrackSegment", "Direction", "its track's facing, the same on every segment seen", SkipKind::Rebuilt },
            Skip { "TrackSegment", "Prototype", "its track's flag, the same on all but one segment seen", SkipKind::Rebuilt },
            Skip { "TrackSegment", "NextSegment", "from the chain of pieces", SkipKind::Rebuilt },
            Skip { "TrackSegment", "PrevSegment", "from the chain of pieces", SkipKind::Rebuilt },
            Skip { "TrackSegment", "BlockSections", "a copy of the ride's own list, read from the ride", SkipKind::Rebuilt },
            Skip { "TrackSegment", "CableLiftTrains", "a copy of the ride's own list, read from the ride", SkipKind::Rebuilt },
            Skip { "TrackSegment", "ReverseCableLiftTrains", "a copy of the ride's own list, read from the ride", SkipKind::Rebuilt },
            Skip { "TrackSegment", "SortedTrains", "a copy of the ride's own list, read from the ride", SkipKind::Rebuilt },
            Skip { "TrackSegment", "ThrillLiftTrains", "a copy of the ride's own list, read from the ride", SkipKind::Rebuilt },
            Skip { "TrackedRidePersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },
            Skip { "SplinePathPersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },
            Skip { "StallPersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },
            Skip { "SpecialAttractionPersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },
            Skip { "ViewingGalleryPersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },
            Skip { "MiniGolfPersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },
            Skip { "WalkAlongTrackPersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },
            Skip { "ChangingRoomPersonInfo", "Matrix", "where the person is, the same as the guest's own place", SkipKind::Rebuilt },

            // Scenery, effects, pools, birds and fish, and the park's own lists.
            Skip { "SceneryItem", "Vendor", "points at an object the file does not hold", SkipKind::NotNeeded },
            Skip { "SceneryItem", "CustomUVProvider", "points at an object the file does not hold", SkipKind::NotNeeded },
            Skip { "SceneryItem", "ParticleSourceEntries", "the effects it gives off now, started again from its model's effect points", SkipKind::Rebuilt },
            Skip { "SceneryItem", "FireworkSlotTransform", "a launcher's aim in a display, read for the launchers a display fires from", SkipKind::NotNeeded },
            Skip { "SceneryItem", "AnimInfoList.AutoLoop", "whether a station gate's or show's motion repeats, set again by its ride as it runs", SkipKind::Rebuilt },
            Skip { "SceneryItem", "AnimInfoList.CurrentAnimation", "which motion a station gate or show plays, set again by its ride as it runs", SkipKind::Rebuilt },
            Skip { "SceneryItem", "AnimInfoList.CurrentAnimationTime", "read where an item has a motion; left only where none has", SkipKind::NotNeeded },
            Skip { "SceneryItem", "AnimInfoList.MarkedForDeletion", "false on all but one motion in every save seen", SkipKind::NotNeeded },
            Skip { "SceneryItemPlacementSingle", "SceneryItem", "points at the item it placed, read with the item", SkipKind::NotNeeded },
            Skip { "QueueTypeGroundSurface", { }, "the colours of a queue path kind no queue in the park uses; read for those in use", SkipKind::NotNeeded },
            Skip { "QueueLineEntertainerBehaviour", "\"SceneryItem\"", "points back at the placed item that carries it, read with the item", SkipKind::NotNeeded },
            Skip { "QueueLineEntertainerBehaviour", "TimeToNextBurst", "counts down to its next burst, started again", SkipKind::NotNeeded },
            Skip { "PassportPostBehaviour", "SeatInfo", "where guests stand at the post now; they find a spot again", SkipKind::NotNeeded },
            Skip { "ObjectMessageConsoleEntry", "Object2", "a second subject only one message seen named; the first is read", SkipKind::NotNeeded },
            Skip { "ObjectMessageConsoleEntry", "NumObjects", "how many subjects it names, which the subjects read tell", SkipKind::NotNeeded },
            Skip { "PreviewWayPointList", { }, "empty in every save seen", SkipKind::NotNeeded },
            Skip { "FireworkDisplay", "DisplayTime", "how far into a display that is not playing; read for one that is", SkipKind::NotNeeded },
            Skip { "FireworkDisplay", "LoopMusic", "off in every save seen", SkipKind::NotNeeded },
            Skip { "FireworkDisplay", "Entries.Height", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "FireworkDisplay", "Entries.ParticleSourceRef", "the effect a shot set going, started again as the display fires it", SkipKind::Rebuilt },
            Skip { "FireworkDisplay", "Entries.Started", "whether a shot has fired, worked out again from how far the display is", SkipKind::Rebuilt },
            Skip { "FireworkDisplayMessageEntry", "FireworkDisplay", "the display a message names; its text and time are read", SkipKind::NotNeeded },
            Skip { "FireworkSlotKeyFrame", "SlotInfo.StorageIndex", "a slot's place in a cache, filler in most saves", SkipKind::NotNeeded },
            Skip { "ParticleSource", { }, "an effect giving off particles now, started again from models' effect points and the displays", SkipKind::Rebuilt },
            Skip { "ParticleBaseDesc", { }, "a copy of an install effect file a park effect uses, read from that file", SkipKind::Rebuilt },
            Skip { "ParticleDesc", { }, "a copy of an install effect file a park effect uses, read from that file", SkipKind::Rebuilt },
            Skip { "ParticleEmitterDesc", { }, "a copy of an install effect file a park effect uses, read from that file", SkipKind::Rebuilt },
            Skip { "LaserSource", { }, "a laser shot firing now; a running display fires its shots again", SkipKind::Rebuilt },
            Skip { "WaterJetSource", { }, "a water jet shot firing now; a running display fires its shots again", SkipKind::Rebuilt },
            Skip { "WaterJetBaseDesc", { }, "a water jet no display shot fires: the cannons' splash and spare designs; read for each jet a display fires", SkipKind::NotNeeded },
            Skip { "WaterJetDesc", { }, "a water jet design no display shot fires; read for each jet a display fires", SkipKind::NotNeeded },
            Skip { "LaserDesc", { }, "a laser design no display shot fires; read for each laser a display fires", SkipKind::NotNeeded },
            Skip { "LaserWritingWord", { }, "a laser's words, read for each laser a display fires", SkipKind::NotNeeded },
            Skip { "LaserWritingLetter", { }, "a laser picture's points, read for each laser a display fires; the rest is the designer's editing data", SkipKind::NotNeeded },
            Skip { "Blender", { }, "a timeline of an effect no display shot fires, or the designer's editing data of one; read for each a display fires", SkipKind::NotNeeded },
            Skip { "ColourBlenderElement", { }, "a point of a timeline no display shot fires; read for each a display fires", SkipKind::NotNeeded },
            Skip { "FloatBlenderElement", { }, "a point of a timeline no display shot fires; read for each a display fires", SkipKind::NotNeeded },
            Skip { "WaterCannonBehaviour", "\"SceneryItem\"", "points back at the placed item that carries it, read with the item", SkipKind::NotNeeded },
            Skip { "WaterCannonBehaviour", "Name", "the numbered placeholder in every save seen", SkipKind::NotNeeded },
            Skip { "WaterCannonBehaviour", "HasPlaced", "true in every save seen", SkipKind::NotNeeded },
            Skip { "WaterCannonBehaviour", "EmitterPoint", "where the water leaves it, taken from its model and place", SkipKind::Rebuilt },
            Skip { "WaterCannonBehaviour", "WaterParticle", "the effect it shoots, taken from its model", SkipKind::Rebuilt },
            Skip { "WaterCannonBehaviour", "User", "the guest at it now; guests come to it again", SkipKind::NotNeeded },
            Skip { "WaterCannonBehaviour", "CannonState", "whether a guest is at it now; guests come to it again", SkipKind::NotNeeded },
            Skip { "WaterCannonBehaviour", "OffsetX", "where it is aimed now; a guest at it aims it again", SkipKind::NotNeeded },
            Skip { "WaterCannonBehaviour", "OffsetY", "where it is aimed now; a guest at it aims it again", SkipKind::NotNeeded },
            Skip { "ShowController", "Display", "points at the show's own display, which names the show back and is read with the displays", SkipKind::Rebuilt },
            Skip { "ShowController", "AttractionReference", "points at its show ride, which its Ride field names too", SkipKind::NotNeeded },
            Skip { "InventibleAnimation", "Name", "read through the attractions that list them; a trick no attraction lists was seen in one park only, at 0 seconds and never invented", SkipKind::NotNeeded },
            Skip { "InventibleAnimation", "Duration", "read through the attractions that list them; a trick no attraction lists was seen in one park only, at 0 seconds and never invented", SkipKind::NotNeeded },
            Skip { "InventibleAnimation", "IsAvailable", "read through the attractions that list them; a trick no attraction lists was seen in one park only, at 0 seconds and never invented", SkipKind::NotNeeded },
            Skip { "InventibleAnimation", "IsHidden", "read through the attractions that list them; a trick no attraction lists was seen in one park only, at 0 seconds and never invented", SkipKind::NotNeeded },
            Skip { "InventibleAnimation", "IsInvented", "read through the attractions that list them; a trick no attraction lists was seen in one park only, at 0 seconds and never invented", SkipKind::NotNeeded },
            Skip { "ShowController", "IconName", "the same icon in every save seen", SkipKind::NotNeeded },
            Skip { "ShowController", "Time", "how far into the show it is; the show starts again from the top", SkipKind::NotNeeded },
            Skip { "ShowController", "LastLoops", "how far into the show it is; the show starts again from the top", SkipKind::NotNeeded },
            Skip { "ShowController", "HasNaturallyFinished", "how far into the show it is; the show starts again from the top", SkipKind::NotNeeded },
            Skip { "ShowController", "WaitRestart", "true in every save seen", SkipKind::NotNeeded },
            Skip { "WaterfallBody", "DepthFactor", "how fast the water looks to fall, worked out again from the drop", SkipKind::Rebuilt },
            Skip { "WaterfallBody", "OBBPos", "the box a click picks it by, made again from its lip", SkipKind::Rebuilt },
            Skip { "WaterfallBody", "OBBExtents", "the box a click picks it by, made again from its lip", SkipKind::Rebuilt },
            Skip { "WaterfallBody", "OBBOr", "the box a click picks it by, made again from its lip", SkipKind::Rebuilt },
            Skip { "WaterfallBody", "OriginalPosLeft", "its lip before the water is set off the cliff, which the lip read gives", SkipKind::Rebuilt },
            Skip { "WaterfallBody", "OriginalPosRight", "its lip before the water is set off the cliff, which the lip read gives", SkipKind::Rebuilt },
            Skip { "WaterfallBody", "ScanLineTilesArray", "scratch from cutting the spillway, leftovers in every save seen", SkipKind::NotNeeded },
            Skip { "Duck", "AnimLooped", "where it is in its motion; it picks one again", SkipKind::NotNeeded },
            Skip { "Duck", "AnimTimesPlayed", "where it is in its motion; it picks one again", SkipKind::NotNeeded },
            Skip { "Duck", "SwimTime", "how long it has swum this way; it picks a way again", SkipKind::NotNeeded },
            Skip { "Fish", "AnimLooped", "where it is in its motion; it picks one again", SkipKind::NotNeeded },
            Skip { "Fish", "AnimTimesPlayed", "where it is in its motion; it picks one again", SkipKind::NotNeeded },
            Skip { "Fish", "SwimTime", "how long it has swum this way; it picks a way again", SkipKind::NotNeeded },
            Skip { "Fish", "SwimSlowAtTarget", "how it nears where it swims to; it picks a way again", SkipKind::NotNeeded },
            Skip { "Seagull", "AnimLooped", "where it is in its motion; it picks one again", SkipKind::NotNeeded },
            Skip { "Seagull", "AnimTimesPlayed", "where it is in its motion; it picks one again", SkipKind::NotNeeded },
            Skip { "LandingRoute", { }, "a bird's way down onto ground or water while flying; it picks a landing again", SkipKind::NotNeeded },
            Skip { "PoolPiece", { }, "a drawn piece of a pool, made again from the pool's tiles; its colours are none in every save seen", SkipKind::Rebuilt },
            Skip { "PoolSurface", { }, "a pool's water surface, its bounds and its tiles, made again from the pool's tiles", SkipKind::Rebuilt },
            Skip { "PoolSegment", "BasePiece", "its drawn piece, made again from the pool's tiles", SkipKind::Rebuilt },
            Skip { "PoolSegment", "Geometry", "its edge shape, made again from its neighbours", SkipKind::Rebuilt },
            Skip { "PoolSegment", "Neighbours", "which tiles beside it are pool, worked out again from the tiles", SkipKind::Rebuilt },
            Skip { "PoolSegment", "Railings", "its edge railings, made again from its neighbours", SkipKind::Rebuilt },
            Skip { "PoolSegment", "PoolSurface", "the water surface it belongs to, made again from the tiles", SkipKind::Rebuilt },
            Skip { "PoolSegment", "PoolBodyIndex", "the body of water it belongs to, made again from the tiles", SkipKind::Rebuilt },
            Skip { "PoolSegment", "Entry", "the pool type, the one default type in every save seen", SkipKind::NotNeeded },
            Skip { "PoolTypeDatabaseEntry", { }, "the pool type, the one default type in every save seen", SkipKind::NotNeeded },
            Skip { "PoolSegment", "Direction", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "PoolSegment", "FlexiColours", "none in every save seen", SkipKind::NotNeeded },
            Skip { "PoolSegment", "Seats", "where swimmers sit at its edge now; they find a spot again", SkipKind::NotNeeded },
            Skip { "PoolExtraBehaviour", "\"SceneryItem\"", "points back at the placed item that carries it, read with the item", SkipKind::NotNeeded },
            Skip { "PoolExtraBehaviour", "Segment", "the pool tile it stands on, found again from its place", SkipKind::Rebuilt },
            Skip { "PoolExtraBehaviour", "Side", "the pool edge it stands on, found again from its place and facing", SkipKind::Rebuilt },
            Skip { "PoolExtraBehaviour", "Seats", "where swimmers sit on it now; they find a spot again", SkipKind::NotNeeded },
            Skip { "PoolWaypointList", { }, "a swimmer's way across the pool now; swimmers find a way again", SkipKind::NotNeeded },
            Skip { "PoolComplex", "ReportedNumPeople", "the swimmers in it, counted again from the swimmers", SkipKind::Rebuilt },
            Skip { "LifeguardChairBehaviour", { }, "the lifeguard sitting in it, whose own record says where they are", SkipKind::Rebuilt },
            Skip { "ChangingRoomInstance", "Name", "the numbered placeholder in every save seen; rooms are numbered again on loading", SkipKind::Rebuilt },
            Skip { "ChangingRoomInstance", "AIDDatabaseEntry", "the room's kind, which its placed item gives", SkipKind::Rebuilt },
            Skip { "ChangingRoomInstance", "Direction", "its facing, which its placed item gives", SkipKind::Rebuilt },
            Skip { "ChangingRoomInstance", "ThoughtsAbout", "what guests think of it, gathered again from the guests' own thoughts", SkipKind::Rebuilt },
            Skip { "ChangingRoomInstance", "MechanicFlaggedFor", "the mechanic coming to it next, whose own job list says so", SkipKind::Rebuilt },
            Skip { "ChangingRoomInstance", "MechanicInfo", "the mechanic sent to it, whose own job list says so", SkipKind::Rebuilt },
            Skip { "ChangingRoomInstance", "FixableStatus", "how far a repair has got; a broken room loads broken by its flags", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "FixableFlags", "how far a repair has got; a broken room loads broken by its flags", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "CleaningFliudCurrent", "the fluid in the tank now; the room cleans with the one chosen, which is read", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "AssessedRunningCost", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "TimeSinceCycle", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "TimeSinceLastBreakdown", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "TimeSinceLastCrash", "never crashed in every save seen", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "TimeSinceLastBreakdownHandle", "how long since the last breakdown message; a new breakdown starts it again", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "TimeSinceLastBreakdownRemind", "how long since the last breakdown message; a new breakdown starts it again", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "TimeSinceMechanicAssignment", "how long the mechanic has been on the way; starts again when one is sent", SkipKind::NotNeeded },
            Skip { "ChangingRoomInstance", "SavedWithExeVersion", "which game version wrote it", SkipKind::NotNeeded },
        };

        // ----- zoo animals, their houses, challenges and the research of pools and show tricks -----

        constexpr std::array kZooSkips {
            Skip { "WildAnimal", "StateStack", "what it is doing; an animal picks its activity again from its needs on loading" },
            Skip { "WildAnimal", "StateStackPointer", "what it is doing; an animal picks its activity again from its needs on loading" },
            Skip { "WildAnimal", "NextState", "what it is doing; an animal picks its activity again from its needs on loading" },
            Skip { "WildAnimal", "WaitingState", "what it is doing; an animal picks its activity again from its needs on loading" },
            Skip { "WildAnimal", "TimeToNextStatsUpdate", "what it is doing; an animal picks its activity again from its needs on loading" },
            Skip { "WildAnimal", "CachedEnclosureAssessment", "its enclosure's rating as it last saw it, worked out again from the enclosure" },
            Skip { "WildAnimal", "CarcassParticleEffectOne", "the flies over a body, started again when one is left" },
            Skip { "WildAnimal", "CarcassParticleEffectTwo", "the flies over a body, started again when one is left" },
            Skip { "WildAnimal", "FeedsMissed", "nought in every save seen; nothing in the original counts it up", SkipKind::NotNeeded },
            Skip { "WildAnimal", "CrateMeSoon", "false in every save seen", SkipKind::NotNeeded },
            Skip { "WildAnimal", "RescueOnGoing", "false in every save seen", SkipKind::NotNeeded },
            Skip { "WildAnimal", "ChangingToCarcass", "false in every save seen", SkipKind::NotNeeded },
            Skip { "WildAnimal", "PreventChaseDecision", "false in every save seen", SkipKind::NotNeeded },
            Skip { "WildAnimal", "CarcassConversionTime", "nought in every save seen", SkipKind::NotNeeded },
            Skip { "WildAnimal", "LastKillTime", "the same in every save seen: no kill yet", SkipKind::NotNeeded },
            Skip { "WildAnimal", "SSLocked", "whether its nature may be drawn again; the nature the park gave it is always kept", SkipKind::NotNeeded },
            Skip { "WildAnimal", "SSSetLocked", "whether its nature may be drawn again; the nature the park gave it is always kept", SkipKind::NotNeeded },
            Skip { "WAS_Decision", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Chase", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Crate", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Follow", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Interrupt", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Move", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_MoveSpline", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_MoveTo", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_PlayWithAnimals", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_PlayWithItem", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Scratch", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_ShowOff", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Sleep", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_SmallTurn", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_Tranquilised", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_UseShelter", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WAS_UseShelterAnim", { }, "a step of what an animal is doing, picked again from its needs on loading" },
            Skip { "WildAnimalLocomotorInLoopOut", { }, "how an animal's current move is played, started again with its next activity" },
            Skip { "WildAnimalLocomotorInterruptAnim", { }, "how an animal's current move is played, started again with its next activity" },
            Skip { "WildAnimalLocomotorMove", { }, "how an animal's current move is played, started again with its next activity" },
            Skip { "WildAnimalLocomotorMoveTo", { }, "how an animal's current move is played, started again with its next activity" },
            Skip { "WildAnimalLocomotorStand", { }, "how an animal's current move is played, started again with its next activity" },
            Skip { "WildAnimalLocomotorTurnTo", { }, "how an animal's current move is played, started again with its next activity" },
            Skip { "WildAnimalVisual", { }, "an animal's drawing, made again from its species' model; its place is read" },
            Skip { "WildAnimalFamily", "Patriarch", "the family's eldest, which its members' parents already tell" },
            Skip { "WildAnimalFamilyMember", "AllOffspring", "a parent's young, which the young's own parents already tell" },
            Skip { "WildAnimalFamilyMember", "Family", "points back at the family the member is in" },
            Skip { "WildAnimalFamilyMember", "Member", "the animal a member stands for, read where an animal's family is followed; one no animal reaches is gone" },
            Skip { "WildAnimalFamilyMember", "Mother", "read where an animal's family is followed; a member no animal reaches is gone" },
            Skip { "WildAnimalFamilyMember", "Father", "read where an animal's family is followed; a member no animal reaches is gone" },
            Skip { "AnimalShelter", "ASDDatabaseEntry", "the house's kind, which the placed house names" },
            Skip { "AnimalShelter", "Direction", "the way the house faces, which the placed house holds" },
            Skip { "AnimalShelter", "DrinkTrough", "the house's troughs, laid out again round the house's model" },
            Skip { "AnimalShelter", "FemaleTrough", "the house's troughs, laid out again round the house's model" },
            Skip { "AnimalShelter", "MaleTrough", "the house's troughs, laid out again round the house's model" },
            Skip { "AnimalShelter", "SleepTrough", "the house's troughs, laid out again round the house's model" },
            Skip { "AnimalShelter", "Hut", "its keeper's hut, found again as the nearest hut placed with the house" },
            Skip { "AnimalShelter", "KeeperComingToFill", "the keeper on the way to fill it, whose own job is picked again" },
            Skip { "AnimalShelter", "WantsRefilling", "whether it is due a fill, judged again from its food, water and feeding schedule" },
            Skip { "AnimalShelter", "Flags", "nought in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalShelter", "HutDoorAnimState", "the hut door's animation, the same in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalShelter", "InvProxys", "empty in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalShelter", "Name", "the same unnumbered placeholder in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalShelter", "Placed", "true in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalShelter", "Prototype", "false in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalShelter", "RunningCosts", "nought in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalShelter", "SavedWithExeVersion", "the version of the game that wrote the file", SkipKind::NotNeeded },
            Skip { "EnclosureManager", "Regions.AssessmentExcitement", "the enclosure's rating, worked out again from its ground, plants, litter and animals" },
            Skip { "EnclosureManager", "Regions.AssessmentIdealPrice", "the enclosure's rating, worked out again from its ground, plants, litter and animals" },
            Skip { "EnclosureManager", "Regions.AssessmentLitter", "the enclosure's rating, worked out again from its ground, plants, litter and animals" },
            Skip { "EnclosureManager", "Regions.AssessmentSize", "the enclosure's rating, worked out again from its ground, plants, litter and animals" },
            Skip { "EnclosureManager", "Regions.AssessmentValid", "the enclosure's rating, worked out again from its ground, plants, litter and animals" },
            Skip { "EnclosureManager", "Regions.AssessmentVegitation", "the enclosure's rating, worked out again from its ground, plants, litter and animals" },
            Skip { "EnclosureManager", "Regions.NumFences", "counted again from the wear of each fence tile" },
            Skip { "EnclosureManager", "Regions.NumberBrokenFences", "counted again from the wear of each fence tile" },
            Skip { "EnclosureManager", "Regions.NumberDamagedFences", "counted again from the wear of each fence tile" },
            Skip { "EnclosureManager", "Regions.RegionFI", "points at the enclosure's fence record, which names its enclosure itself" },
            Skip { "EnclosureManager", "Regions.Valid", "read for each enclosure; left only where the park has none", SkipKind::NotNeeded },
            Skip { "EnclosureManager", "Regions.Entry", "read for each enclosure in use; one no longer in use keeps a stale gate", SkipKind::NotNeeded },
            Skip { "EnclosureManager", "Regions.RegionFI", "the enclosure's fence upkeep, read on its own; it names its enclosure too", SkipKind::Rebuilt },
            Skip { "WildAnimal", "AdoptionList", "read wherever an animal has adopters; left only where every list is empty", SkipKind::NotNeeded },
            Skip { "InventibleAnimation", "Index", "a trick's place in its show's list, which the list's order gives" },
            Skip { "InventibleAnimation", "ShowSkin", "the show window's frame, which the show's own kind gives" },
            Skip { "EnclosureTypeDatabaseEntry", "SystemName", "the same three fence kinds in every save seen", SkipKind::NotNeeded },
            Skip { "WAIDatabaseEntry", "SymbolName", "the same seven toys in every save seen", SkipKind::NotNeeded },
            Skip { "Trough", { }, "which animals use a trough, worked out again as they eat" },
            Skip { "FoodTrough", "TroughMembers", "which animals use a trough, worked out again as they eat" },
            Skip { "FoodTrough", "Type", "nought in every save seen", SkipKind::NotNeeded },
            Skip { "TroughFood", "IdealHeight", "where a food item lies in its trough, laid out again as the keeper fills it" },
            Skip { "TroughFood", "Or", "where a food item lies in its trough, laid out again as the keeper fills it" },
            Skip { "TroughFood", "Pos", "where a food item lies in its trough, laid out again as the keeper fills it" },
            Skip { "TroughFood", "ResourceName", "the food's look, which the species' diet gives" },
            Skip { "Challenge", "UnlockAnimal", "a species a prize would unlock, empty in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalSalesProfitCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "CoasterCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "EnclosureIncomeCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "EnclosureVisitorsCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "MinAnimalHealthCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "NumAnimalsOfSpeciesCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "ParkGuestsCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "ParkRatingCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "ParkValueCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "PoolGuestsCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "ReleaseAnimalsCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "RepayLoanCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "RideIncomeCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "ViewingGalleriesCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "VIPCondition", "ChallengeId", "read for a challenge's condition; a scenario goal's names none, as IsChallengeCondtion says" },
            Skip { "VIPCondition", "Fame", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "VIPCondition", "InitialEnergy", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "VIPCondition", "InitialHappiness", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "VIPCondition", "NauseaTolerance", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "VIPCondition", "PreferredIntersity", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "VIPCondition", "SpecifyFlags", "the same in every save seen", SkipKind::NotNeeded },
            Skip { "VIPCondition", "VIPFlags", "no flags in any save seen: nought, or leftover memory with no pattern", SkipKind::NotNeeded },
            Skip { "VIPCondition", "CheckTime", "when the goal is next checked, which the simulation's own schedule sets" },
            Skip { "VIPCondition", "VIPRoute", "points at the VIP's route, which is no object of the file while no VIP has come", SkipKind::NotNeeded },
            Skip { "VIPCondition", "VIPReference", "points at the VIP once one has come; no object of the file while the goal has not started, as in every save seen", SkipKind::NotNeeded },
            Skip { "VIPRoute", { }, "the VIP's route through the park, empty in every save seen", SkipKind::NotNeeded },
            Skip { "Money", "CumulativeExpendature.OtherAnimalSpending.SystemName", "the animal lines' label, the same in every save seen", SkipKind::NotNeeded },
            Skip { "Money", "MonthlyExpendature.OtherAnimalSpending.SystemName", "the animal lines' label, the same in every save seen", SkipKind::NotNeeded },
            Skip { "Money", "CumulativeExpendature.WildSpeciesExpenditure", "the species' animal lines, read wherever a period has any; left only where every month's list is empty", SkipKind::NotNeeded },
            Skip { "Money", "MonthlyExpendature.WildSpeciesExpenditure", "the species' animal lines, read wherever a period has any; left only where every month's list is empty", SkipKind::NotNeeded },
            Skip { "RegionFI", "MechanicFlaggedFor", "the mechanic coming to mend the fence; free mechanics are sent again to its worn tiles", SkipKind::Rebuilt },
            Skip { "RegionFI", "MechanicInfo", "the mechanic sent to mend the fence; free mechanics are sent again to its worn tiles", SkipKind::Rebuilt },
            Skip { "RegionFI", "LastConditionEvaluation", "the fence's condition, worked out again from the wear of each fence tile" },
        };

        // ----- people: guests, staff, their groups and what they leave about -----

        constexpr std::array<std::string_view, 8> kStaffClasses { "Handyman", "Mechanic", "ParkInspector", "Vendor", "SecurityGuard", "Entertainer", "LifeGuard", "AnimalKeeper" };

        enum class Whose : u8
        {
            Everyone,
            Staff,
            StaffButInspector, ///< The inspector rides and queues like a guest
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
            PersonSkip { Whose::Everyone, "FallVel", "how fast a person dropped by the player falls, started afresh as each fall begins; no one is falling in any save seen", SkipKind::NotNeeded },
            PersonSkip { Whose::Everyone, "PerceivedQueueingTime", "the wait as felt, shorter than the real one only where a queue entertains; the real wait is kept", SkipKind::NotNeeded },
            // The inspector rides and queues on a visit; theirs are read.
            PersonSkip { Whose::StaffButInspector, "NumRidesDone", "0 for every staff member seen: staff do not ride", SkipKind::NotNeeded },
            PersonSkip { Whose::StaffButInspector, "QueueingTime", "0 for every staff member seen: staff do not queue", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "StationToGetOffAt", "the same for every staff member seen: staff do not ride", SkipKind::NotNeeded },
            PersonSkip { Whose::Staff, "VomitStarted", "false for every staff member seen: staff do not ride", SkipKind::NotNeeded },
        };

        constexpr std::array kPeopleSkips {
            Skip { "Guest", "AngryFace", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "Guest", "StatsTimer", "0 in every save seen", SkipKind::NotNeeded },
            Skip { "Guest", "LastThoughtAboutKillingAnimalTime", "never, in every save seen", SkipKind::NotNeeded },
            Skip { "Guest", "VomitStarted", "set once a bout of sickness has left its mess, which loads as litter of its own", SkipKind::NotNeeded },
            Skip { "Guest", "FlockSpeedFactorSmoother", "eases their pace into their group's, which settles again within moments" },
            Skip { "GuestGroup", "UsingPatchedIntensities", "true in every save that has it", SkipKind::NotNeeded },
            Skip { "HoldHandsRouteController", "WayPoints.count", "how many points the way has, which its list of points tells" },
            Skip { "PersistentObjectsSeen", "ObjectsSeen.Object", "only on lists no guest names any more, left behind by guests who have gone; a guest's own list is read", SkipKind::NotNeeded },
            Skip { "PersistentObjectsSeen", "ObjectsSeen.Time", "only on lists no guest names any more, left behind by guests who have gone; a guest's own list is read", SkipKind::NotNeeded },
            Skip { "GuestDemographics", "Pop_", "the same mix of ages and sexes in every save seen", SkipKind::NotNeeded },
            Skip { "GuestDemographics", "Prob_", "the same chances in every save seen", SkipKind::NotNeeded },
            Skip { "ParkInspector", "IncState", "true in every save seen", SkipKind::NotNeeded },
            Skip { "Mechanic", "Jobs.BestEntrance", "which of the ride's entrances they make for, chosen again as they set out" },
            Skip { "Mechanic", "Jobs.RealAttraction", "the same ride as the job's Attraction in every save seen", SkipKind::NotNeeded },
            Skip { "Mechanic", "Jobs.Status", "which job they are on, always the first, as the list's order says" },
            Skip { "Mechanic", "RealMechanicInfo", "points at no object the file holds, in every save seen", SkipKind::NotNeeded },
            Skip { "AnimalKeeper", "Location", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "AnimalKeeper", "HolderBackup", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "AnimalKeeper", "NextShelterSubState", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "AnimalKeeper", "Reverse", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "AnimalKeeper", "SheltersToFillTop", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "AnimalKeeper", "SplinePos", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "AnimalKeeper", "TargetData", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "AnimalKeeper", "TroughsRefilledInThisShelter", "where the keeper is in their round of their house: which shelter, trough and step next, picked again as their work goes on" },
            Skip { "ParkInspector", "EvaluationHandler.RTIT_", "how long each report about the attraction stays held back; one looked at lately waits afresh, the others come again as found" },
            Skip { "ParkInspector", "WatchTime", "how long they have watched a worker, started again as they pick one to watch" },
            Skip { "ParkInspector", "SubStateTimer", "how far into their present step they are, started again" },
            Skip { "ParkInspector", "Contemplate", "the short idle pause they take after a full lap of their tasks; they go on with the next task", SkipKind::NotNeeded },
            Skip { "ParkInspector", "AnimSequence", "the short idle pause they take after a full lap of their tasks; they go on with the next task", SkipKind::NotNeeded },
            Skip { "ParkInspector", "AnimSequenceIndex", "the short idle pause they take after a full lap of their tasks; they go on with the next task", SkipKind::NotNeeded },
            Skip { "ParkInspector", "LastThoughtAboutTrappedPersonInEnclosureTime", "never, in every save seen", SkipKind::NotNeeded },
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
        for (const Skip& s : kZooSkips)
            if (s.class_name == class_name && names(s.field))
                return SkipReason { .kind = s.kind, .why = s.reason };
        const bool staff = std::ranges::contains(kStaffClasses, class_name);
        if (staff || class_name == "Guest")
            for (const PersonSkip& s : kPersonSkips)
                if ((s.whose == Whose::Everyone || (staff && !(s.whose == Whose::StaffButInspector && class_name == "ParkInspector"))) && names(s.field))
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
