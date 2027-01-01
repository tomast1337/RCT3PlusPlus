// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/rides.hpp"

#include "core/minus_one.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <ranges>
#include <span>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace rct3::save::model
{

    namespace
    {

        // ---------------------------------------------------------------------------------------------------------
        // The one table of format identifiers this loader keys on: class names and attribute names as they appear
        // in the save's class table.
        namespace id
        {
            // Classes
            constexpr std::string_view kTrackedRide = "TrackedRideInstance";
            constexpr std::string_view kFlatRide = "AnimatedRideInstance";
            constexpr std::string_view kSpecial = "SpecialAttractionInstance";
            constexpr std::string_view kStall = "StallInstance";
            constexpr std::string_view kGallery = "ViewingGalleryInstance";
            constexpr std::string_view kTrack = "Track";
            constexpr std::string_view kSegment = "TrackSegment";
            constexpr std::string_view kPiece = "TrackPiece";
            constexpr std::string_view kPlatform = "TrackPlatformPiece";
            constexpr std::string_view kTrain = "RideTrainInstance";
            constexpr std::string_view kCar = "RideCarInstance";
            constexpr std::string_view kQueueLine = "QueueLine";
            constexpr std::string_view kFakeQueueLine = "FakeQueueLine";
            constexpr std::string_view kQueueTile = "PathQueue";
            constexpr std::string_view kStationHolder = "RideStations";
            constexpr std::string_view kShopItem = "ShopItemInstance";
            constexpr std::string_view kShopExtra = "ShopExtraInstance";
            constexpr std::string_view kRiderSeat = "TrackedRidePersonInfo";

            // Attraction base
            constexpr std::string_view kKindAsset = "AIDDatabaseEntry";
            constexpr std::string_view kName = "Name";
            constexpr std::string_view kState = "State";
            constexpr std::string_view kFlags = "Flags";
            constexpr std::string_view kBuildTime = "BuildTime";
            constexpr std::string_view kTotalGuests = "TotalGuests";
            constexpr std::string_view kTotalProfit = "TotalProfit";
            constexpr std::string_view kRunningCost = "AssessedRunningCost";
            constexpr std::string_view kPopularity = "Popularity";
            constexpr std::string_view kSatisfaction = "Satisfaction";
            constexpr std::string_view kRepair = "FixableStatus";
            constexpr std::string_view kSinceInspection = "TimeSinceLastInspection";
            constexpr std::string_view kSinceBreakdown = "TimeSinceLastBreakdown";
            constexpr std::string_view kSinceCrash = "TimeSinceLastCrash";
            constexpr std::string_view kSinceMechanicSent = "TimeSinceMechanicAssignment";
            constexpr std::string_view kFixableFlags = "FixableFlags";
            constexpr std::string_view kPlacement = "Scenery";
            constexpr std::string_view kDirection = "Direction";
            constexpr std::string_view kIntervals = "IntervalData";
            constexpr std::string_view kIntervalGuests = "GuestsPerInterval";
            constexpr std::string_view kIntervalIncome = "IncomePerInterval";
            constexpr std::string_view kIntervalLosses = "LossesPerInterval";
            constexpr std::string_view kThoughts = "ThoughtsAbout";
            constexpr std::string_view kThoughtGuest = "GuestReference";
            constexpr std::string_view kThoughtId = "Thought";
            constexpr std::string_view kThoughtTime = "Time";
            constexpr std::string_view kThoughtVariant = "Variant";
            constexpr std::string_view kThoughtAbout = "About";
            constexpr std::string_view kColour0 = "COL0";
            constexpr std::string_view kColour1 = "COL1";
            constexpr std::string_view kColour2 = "COL2";

            // Asset symbol and overlay per class
            constexpr std::string_view kTrackedSymbol = "TrackedRideSymbolName";
            constexpr std::string_view kTrackedOverlay = "TrackedRideOverlayName";
            constexpr std::string_view kFlatSymbol = "AnimatedRideSymbolName";
            constexpr std::string_view kFlatOverlay = "AnimatedRideOverlayName";
            constexpr std::string_view kSpecialSymbol = "SpecialAttractionSymbolName";
            constexpr std::string_view kSpecialOverlay = "SpecialAttractionOverlayName";
            constexpr std::string_view kStallSymbol = "StallSymbolName";
            constexpr std::string_view kStallOverlay = "StallOverlayName";
            // Viewing galleries name their kind by its asset entry alone, and keep their panels' placements.
            constexpr std::string_view kGalleryPanels = "Gallery";
            constexpr std::string_view kGalleryFence = "EnclosureTypeDatabaseEntry";
            constexpr std::string_view kGalleryFenceName = "SystemName";
            constexpr std::string_view kGalleryInspectEvery = "InspectionInterval";

            // Ride
            constexpr std::string_view kOpMode = "OpMode";
            constexpr std::string_view kTicket = "TicketPrice";
            constexpr std::string_view kMusic = "RideMusicSelection";
            constexpr std::string_view kAssessment = "RideAssessmentResults";
            constexpr std::string_view kAssessValid = "AssessmentIsValid";
            constexpr std::string_view kAssessRatings = "AssessmentRatings";
            constexpr std::string_view kAssessReliability = "AssessmentReliability";
            constexpr std::string_view kAssessCover = "AssessmentUnderCover";
            constexpr std::string_view kAssessValue = "AssessmentValue";
            constexpr std::string_view kStats = "TrackedRideStats";
            constexpr std::string_view kTesting = "TrackedRideTesting";
            constexpr std::string_view kResultsCurrent = "Results";
            constexpr std::string_view kResultsSaved = "SavedTrackedRideTestResults";
            constexpr std::string_view kResultsCombined = "CombinedTrackedRideTestResults";
            constexpr std::string_view kMaxSpeed = "MaxSpeed";
            constexpr std::string_view kAverageSpeed = "AverageSpeed";
            constexpr std::string_view kRideTime = "RideTime";
            constexpr std::string_view kRideLength = "RideLength";
            constexpr std::string_view kMaxPositiveG = "MaxPositiveVerticalG";
            constexpr std::string_view kMaxNegativeG = "MaxNegativeVerticalG";
            constexpr std::string_view kMaxLateralG = "MaxLateralG";
            constexpr std::string_view kAirTime = "AirTime";
            constexpr std::string_view kDrops = "NDrops";
            constexpr std::string_view kHighestDrop = "HighestDropHeight";
            constexpr std::string_view kInversions = "NInversions";
            constexpr std::string_view kLiftHills = "NLiftHills";
            constexpr std::string_view kCorners = "CornerCounts";
            constexpr std::string_view kBankedCorners = "BankedCornerCounts";
            constexpr std::string_view kSlopedCorners = "SlopedCornerCounts";
            constexpr std::string_view kCorner90 = "n90";
            constexpr std::string_view kCorner180 = "n180";
            constexpr std::string_view kCorner270 = "n270";
            constexpr std::string_view kCorner360 = "n360";
            constexpr std::string_view kSections = "TrackSectionCounts";
            constexpr std::string_view kSectionNames[7] = { "nWaterSplash", "nRapids", "nSpinningTunnel", "nWaterFall", "nTurnTable", "nWhirlpool", "nHelices" };
            constexpr std::string_view kValid = "Valid";
            constexpr std::string_view kGraphSpeed = "GraphSpeed";
            constexpr std::string_view kGraphAccel = "GraphAcceleration";
            constexpr std::string_view kGraphAltitude = "GraphAltitude";
            constexpr std::string_view kGraphVertical = "GraphVerticalG";
            constexpr std::string_view kGraphLateral = "GraphLateralG";
            constexpr std::string_view kGraphValues = "values";
            constexpr std::string_view kBreakdownType = "m_breakdownType";
            constexpr std::string_view kLastBreakdownType = "m_lastBreakdownType";
            constexpr std::string_view kBreakdownStation = "m_breakdownStation";
            constexpr std::string_view kBreakdownTrain = "m_breakdownTrain";
            constexpr std::string_view kBreakdownCar = "m_breakdownCar";
            constexpr std::string_view kBreakdownSeat = "m_breakdownSeatIndex";
            constexpr std::string_view kInspectionInterval = "m_inspectionInterval";
            constexpr std::string_view kInspectionMinutes = "m_minutesSinceLastInspection";
            constexpr std::string_view kReliability = "m_reliability";
            constexpr std::string_view kDowntime = "m_downTimeCounters";
            constexpr std::string_view kDowntimePercent = "m_downTimePercent";
            constexpr std::string_view kBlockSectioned = "BlockSectionedMode";
            constexpr std::string_view kSyncTrains = "SyncTrains";
            constexpr std::string_view kLeaveIfEnters = "LeaveIfAnotherTrainEntersStation";
            constexpr std::string_view kMinWait = "MinWaitTime";
            constexpr std::string_view kMaxWait = "MaxWaitTime";
            constexpr std::string_view kWaitForLoad = "WaitForLoad";
            constexpr std::string_view kLaunchSpeed = "LaunchSpeed";
            constexpr std::string_view kLiftSpeed = "LiftChainSpeed";
            constexpr std::string_view kBrakeSpeed = "BrakeSpeed";
            constexpr std::string_view kBlockBrakeOff = "BlockBrakeOffSpeed";
            constexpr std::string_view kFixedSpeed = "FixedSpeed";
            constexpr std::string_view kCircuitsRun = "NumCircuits";
            constexpr std::string_view kFriction = "FrictionMultiplier";
            constexpr std::string_view kDepartureInterval = "DepartureIntervalSecs";
            constexpr std::string_view kCarLights = "CarLightFlexiColours";
            constexpr std::string_view kRaceInProgress = "RaceInProgress";
            constexpr std::string_view kRaceOver = "RaceOver";
            constexpr std::string_view kRaceWinner = "RaceWinnerIndex";
            constexpr std::string_view kRaceSince = "SecondsSinceEndOfRace";
            constexpr std::string_view kCarColours = "CarFlexiColours";
            constexpr std::string_view kFenceColours = "FenceFlexiColours";
            constexpr std::string_view kQueueColours = "QueueFlexiColours";
            constexpr std::string_view kFence = "Fence";
            constexpr std::string_view kOverrideFence = "OverrideFence";
            constexpr std::string_view kPlatformStyle = "PlatformStyle";
            constexpr std::string_view kPlatformType = "PlatformType";
            constexpr std::string_view kTrack_ = "Track";
            constexpr std::string_view kTrains = "Trains";
            constexpr std::string_view kTrainCount = "NTrains";
            constexpr std::string_view kCarsPerTrain = "NCarsPerTrain";
            constexpr std::string_view kTrainSelection = "TrainSelection";
            constexpr std::string_view kSeats = "RideSeats";
            constexpr std::string_view kSeatCar = "TrainCarNo";
            constexpr std::string_view kSeatSeat = "TrainCarSeatNo";
            constexpr std::string_view kSeatTrain = "TrainNo";
            constexpr std::string_view kBlockSections = "BlockSections";
            constexpr std::string_view kSortedTrains = "SortedTrains";
            constexpr std::string_view kCableLift = "CableLiftTrains";
            constexpr std::string_view kThrillLift = "ThrillLiftTrains";
            constexpr std::string_view kReverseCableLift = "ReverseCableLiftTrains";
            constexpr std::string_view kRideState = "RideState";
            constexpr std::string_view kRideStateTime = "RideStateTime";
            constexpr std::string_view kPeopleOnRide = "PeopleOnRide";
            constexpr std::string_view kLoops = "NumLoops";
            constexpr std::string_view kTotalWithdrawn = "TotalWithdrawn";
            constexpr std::string_view kRiderRide = "Attraction";
            constexpr std::string_view kRider = "Person";
            constexpr std::string_view kRiderSeatIndex = "SeatIndex";

            // Shows
            constexpr std::string_view kShow = "ShowController";
            constexpr std::string_view kShowRide = "Ride";
            constexpr std::string_view kShowTricks = "AvailableAnimations";
            constexpr std::string_view kShowOrder = "AnimationSequence";
            constexpr std::string_view kTrick = "InventibleAnimation";
            constexpr std::string_view kTrickName = "Name";
            constexpr std::string_view kTrickSeconds = "Duration";
            constexpr std::string_view kTrickHidden = "IsHidden";
            constexpr std::string_view kTrickAvailable = "IsAvailable";
            constexpr std::string_view kTrickInvented = "IsInvented";
            constexpr std::string_view kAverageWithdrawn = "AverageWithdrawn";

            // Stations and queues
            constexpr std::string_view kStations = "RideStations";
            constexpr std::string_view kStationHolderRef = "RideStationsObj";
            constexpr std::string_view kEntrance = "Entrance";
            constexpr std::string_view kExit = "Exit";
            constexpr std::string_view kEntranceTimer = "EntranceTimeRemaining";
            constexpr std::string_view kExitTimer = "ExitTimeRemaining";
            constexpr std::string_view kQueueLineRef = "QueueLine";
            constexpr std::string_view kQueueTime = "m_queueTimeSecs";
            constexpr std::string_view kQueueSize = "QueueSize";
            constexpr std::string_view kQueueGuests = "Queue";

            // Track
            constexpr std::string_view kFirstSegment = "FirstSegment";
            constexpr std::string_view kLastSegment = "LastSegment";
            constexpr std::string_view kTrackRide = "TrackedRideInstance";
            constexpr std::string_view kPrototype = "Prototype";
            constexpr std::string_view kTrackColours = "TrackFlexiColours";
            constexpr std::string_view kTunnelLight = "TunnelLightColour";
            constexpr std::string_view kNextSegment = "NextSegment";
            constexpr std::string_view kFirstPiece = "FirstPiece";
            constexpr std::string_view kLastPiece = "LastPiece";
            constexpr std::string_view kPieceSymbol = "SYMBOLNAME";
            constexpr std::string_view kPieceAsset = "SIDDatabaseEntry";
            constexpr std::string_view kPieceScenery = "SceneryItem";
            constexpr std::string_view kPlacementField = "SceneryItemDataField";
            constexpr std::string_view kPosX = "POSX";
            constexpr std::string_view kPosZ = "POSZ";
            constexpr std::string_view kHeight = "HEIGHT";
            constexpr std::string_view kHeightAdjust = "HEIGHTADJUST";
            constexpr std::string_view kPieceDirection = "DIRECTION";
            constexpr std::string_view kPieceCorner = "CORNER";
            constexpr std::string_view kReversed = "Reversed";
            constexpr std::string_view kStartDistance = "StartDistance";
            constexpr std::string_view kStartDistanceBack = "StartDistanceBackwardsSpline";
            constexpr std::string_view kPieceColours = "FlexiColourField";
            constexpr std::string_view kPieceBrake = "BrakeSpeed";
            constexpr std::string_view kPieceHolding = "HoldingTime";
            constexpr std::string_view kPieceCarTurn = "UserAngleDegrees";
            constexpr std::string_view kPieceSpinLock = "SpinLockAngle";
            constexpr std::string_view kPieceTunnelLights = "TunnelLightColours";
            constexpr std::string_view kSpiralLift = "SpiralLiftHillDistance";
            constexpr std::string_view kArmAngles = "RobotArmAngles";
            constexpr std::string_view kArmAnglesList = "Angles";
            constexpr std::string_view kArmAnglesSet = "Set";
            constexpr std::string_view kPieceSpeed = "Speed";
            constexpr std::string_view kNext = "Next";
            constexpr std::string_view kPrev = "Prev";
            constexpr std::string_view kPieceSegment = "Segment";
            constexpr std::string_view kPiecePlatform = "PlatformPiece";
            constexpr std::string_view kPlatformPiece = "TrackPiece";

            // Placement records and asset entries
            constexpr std::string_view kPlacedItem = "SceneryItem";
            constexpr std::string_view kEntrySymbol = "SYMBOLNAME";
            constexpr std::string_view kEntryOverlay = "OVERLAYFILENAME";

            // Trains and cars
            constexpr std::string_view kTrainRide = "TrackedRideInstance";
            constexpr std::string_view kCars = "Cars";
            constexpr std::string_view kWhichTrain = "WhichTrain";
            constexpr std::string_view kStateTime = "StateTime";
            constexpr std::string_view kFrontPiece = "FrontTrackPiece";
            constexpr std::string_view kRearPiece = "RearTrackPiece";
            constexpr std::string_view kDistance = "Distance";
            constexpr std::string_view kSpeed = "Speed";
            constexpr std::string_view kAccel = "Accel";
            constexpr std::string_view kStation = "Station";
            constexpr std::string_view kStartStation = "StartStation";
            constexpr std::string_view kOnStation = "OnWhichStation";
            constexpr std::string_view kCircuits = "CicuitCount";
            constexpr std::string_view kShuttle = "ShuttleDirection";
            constexpr std::string_view kStaticFriction = "StaticFrictionCoeff";
            constexpr std::string_view kDynamicFriction = "DynamicFrictionCoeff";
            constexpr std::string_view kMass = "Mass";
            constexpr std::string_view kLength = "Length";
            constexpr std::string_view kTrainSymbol = "RideTrainSymbolName";
            constexpr std::string_view kTrainOverlay = "RideTrainOverlayName";
            constexpr std::string_view kCarVariant = "WhichRideCarSIVVariant";
            constexpr std::string_view kWaterWaves = "TrackWaterWaveFactors";
            constexpr std::string_view kCarTrain = "RideTrainInstance";
            constexpr std::string_view kWhichCar = "WhichCar";
            constexpr std::string_view kCarCount = "NCars";
            constexpr std::string_view kCarSlot = "WhichRideTrainCar";
            constexpr std::string_view kPeeps = "NumPeepsInCar";
            constexpr std::string_view kCrash = "CrashState";
            constexpr std::string_view kWreckPos = "Pos";
            constexpr std::string_view kWreckVelocity = "Vel";
            constexpr std::string_view kWreckSpin = "AngVel";
            constexpr std::string_view kWreckLeft = "ExplodeDuration";
            constexpr std::string_view kWreckLandings = "BounceCount";
            constexpr std::string_view kCarStats = "Stats";
            constexpr std::string_view kStatPos = "Pos";
            constexpr std::string_view kStatPosValid = "PosValid";
            constexpr std::string_view kStatOrient = "Orient";
            constexpr std::string_view kStatPiece = "TrackPiece";
            constexpr std::string_view kFrontWheel = "FrontWheelDistance";
            constexpr std::string_view kOffTrackPosition = "OffTrackPosition";
            constexpr std::string_view kOffTrackOrient = "OffTrackOrient";
            constexpr std::string_view kOffTrackMarks = "OffTrackWayPoint";
            constexpr std::string_view kMarksNext = "word1";
            constexpr std::string_view kMarksPoints = "points";
            constexpr std::string_view kOffTrackOnMark = "OffTrackWayPointTime";
            constexpr std::string_view kOffTrackBackOn = "OffTrackDestinationBackOnTrack";
            constexpr std::string_view kRearWheel = "RearWheelDistance";
            constexpr std::string_view kRacing = "Racing";
            constexpr std::string_view kIsRacing = "IsRacing";
            constexpr std::string_view kTopSpeed = "TopSpeed";
            constexpr std::string_view kRacingAccel = "Accel";
            constexpr std::string_view kRacingDecel = "Decel";
            constexpr std::string_view kLanePosition = "LanePosition";
            constexpr std::string_view kLaneState = "LaneState";
            constexpr std::string_view kLaneChange = "LaneChangeProbability";
            constexpr std::string_view kApex = "ApexProbability";
            constexpr std::string_view kSlowOnCorner = "SlowOnCornerFactor";
            constexpr std::string_view kRowDecided = "DecidedWantLeftOnRaceOver";
            constexpr std::string_view kWantsLeftRow = "WantLeftOnRaceOver";
            constexpr std::string_view kSlowOnCornerTimer = "SlowOnCornerTimer";
            constexpr std::string_view kStationaryTimer = "StationaryTimer";
            constexpr std::string_view kWideWater = "WideWater";
            constexpr std::string_view kWideWaterOn = "Active";
            constexpr std::array<std::string_view, 6> kWideWaterParts { "CarRadius", "ExternalLanePos", "LaneOffset", "LaneVel", "SpinTimer", "SpinTorque" };

            // Stalls
            constexpr std::string_view kShopItems = "ShopItems";
            constexpr std::string_view kShopExtras = "ShopExtras";
            constexpr std::string_view kItemAsset = "CIDEntry";
            constexpr std::string_view kItemKindSymbol = "SymbolName"; // On the carried-item asset entry
            constexpr std::string_view kPrice = "Price";
            constexpr std::string_view kSold = "TotalSold";
            constexpr std::string_view kItemStall = "Stall";
            constexpr std::string_view kSaleItem = "SaleItem";
            constexpr std::string_view kItemColours[3] = { "FlexiColour0", "FlexiColour1", "FlexiColour2" };
            constexpr std::string_view kExtraSetting = "Setting";
            constexpr std::string_view kItemExtras = "Extras";
            constexpr std::string_view kSyncStalls = "SyncStallsOfSameType";
            constexpr std::string_view kStockBySex = "PeepSpecificInventory";
            constexpr std::string_view kStockSex = "Sex";
            constexpr std::string_view kStockList = "Inventory"; // Of bools, each a one-field record the file flattens
            constexpr std::string_view kSellsAs = "ApparentStallAIDEntry";
        } // namespace id

        // ---------------------------------------------------------------------------------------------------------
        // Null-safe typed access to a decoded value.

        constexpr f32 kFloatLimit = 1.0e8f; // larger magnitudes are uninitialised fill, not data

        class View
        {
        public:
            View() = default;
            explicit View(std::optional<const Value&> v)
                : v_(v)
            {
            }

            [[nodiscard]] View operator[](std::string_view name) const
            {
                return View(v_ ? v_->field(name) : std::nullopt);
            }
            [[nodiscard]] bool present() const
            {
                return v_.has_value();
            }

            [[nodiscard]] i64 integer(i64 def = 0) const
            {
                if (!v_)
                    return def;
                switch (v_->kind())
                {
                    case ValueKind::Integer:
                        return v_->as_integer();
                    case ValueKind::Bool:
                        return v_->as_bool() ? 1 : 0;
                    case ValueKind::Float:
                    {
                        const f32 f = v_->as_float();
                        if (!std::isfinite(f) || std::fabs(f) > kFloatLimit)
                            return def;
                        return static_cast<i64>(f);
                    }
                    default:
                        return def;
                }
            }
            [[nodiscard]] i32 read_i32(i32 def = 0) const
            {
                return static_cast<i32>(integer(def));
            }
            [[nodiscard]] f32 number(f32 def = 0) const
            {
                if (!v_)
                    return def;
                f32 f = def;
                if (v_->kind() == ValueKind::Float)
                    f = v_->as_float();
                else if (v_->kind() == ValueKind::Integer)
                    f = static_cast<f32>(v_->as_integer());
                else
                    return def;
                if (!std::isfinite(f) || std::fabs(f) > kFloatLimit)
                    return def;
                return f;
            }
            [[nodiscard]] bool boolean(bool def = false) const
            {
                if (!v_ || (v_->kind() != ValueKind::Bool && v_->kind() != ValueKind::Integer))
                    return def;
                return v_->kind() == ValueKind::Bool ? v_->as_bool() : v_->as_integer() != 0;
            }
            [[nodiscard]] std::string text() const
            {
                if (!v_ || v_->kind() != ValueKind::String)
                    return { };
                return std::string(v_->text());
            }
            [[nodiscard]] u64 ref() const
            {
                return (v_ && v_->kind() == ValueKind::Reference) ? v_->as_reference() : 0;
            }
            [[nodiscard]] std::span<const Value> items() const
            {
                if (!v_ || v_->kind() != ValueKind::List)
                    return { };
                return v_->items();
            }
            [[nodiscard]] std::span<const f32> floats() const
            {
                if (!v_)
                    return { };
                switch (v_->kind())
                {
                    case ValueKind::Vector3:
                    case ValueKind::Orientation:
                    case ValueKind::Matrix44:
                    case ValueKind::FloatArray:
                        return v_->floats();
                    default:
                        return { };
                }
            }

        private:
            std::optional<const Value&> v_;
        };

        [[nodiscard]] RideColours colours_of(View v, std::string_view a, std::string_view b, std::string_view c)
        {
            return { static_cast<u8>(v[a].integer()), static_cast<u8>(v[b].integer()), static_cast<u8>(v[c].integer()) };
        }
        [[nodiscard]] RideColours colours_of(View v)
        {
            return colours_of(v, id::kColour0, id::kColour1, id::kColour2);
        }

        // ---------------------------------------------------------------------------------------------------------
        // Load context

        enum class Role : u8
        {
            Other,
            TrackedRide,
            FlatRide,
            Special,
            Stall,
            Gallery,
            Track,
            Segment,
            Piece,
            Platform,
            Train,
            Car,
            QueueLine,
            QueueTile,
            StationHolder,
            ShopItem,
            ShopExtra,
            RiderSeat,
        };

        [[nodiscard]] Role role_of(std::string_view name)
        {
            struct Entry
            {
                std::string_view name;
                Role role;
            };
            static constexpr Entry kTable[] = {
                { id::kTrackedRide, Role::TrackedRide }, { id::kFlatRide, Role::FlatRide },           { id::kSpecial, Role::Special },   { id::kStall, Role::Stall },         { id::kGallery, Role::Gallery },     { id::kTrack, Role::Track }, { id::kSegment, Role::Segment }, { id::kPiece, Role::Piece }, { id::kPlatform, Role::Platform }, { id::kTrain, Role::Train }, { id::kCar, Role::Car }, { id::kQueueLine, Role::QueueLine }, { id::kFakeQueueLine, Role::QueueLine },
                { id::kQueueTile, Role::QueueTile },     { id::kStationHolder, Role::StationHolder }, { id::kShopItem, Role::ShopItem }, { id::kShopExtra, Role::ShopExtra }, { id::kRiderSeat, Role::RiderSeat },
            };
            for (const auto& e : kTable)
            {
                if (e.name == name)
                    return e.role;
            }
            return Role::Other;
        }

        struct PieceRecord
        {
            TrackPiece piece;
            ObjectId next = 0;
            ObjectId prev = 0;
            ObjectId segment_ref = 0;
            ObjectId platform_ref = 0;
        };

        struct PlatformRecord
        {
            TrackPlatform platform;
            ObjectId piece_ref = 0;
        };

        class Loader
        {
        public:
            Loader(const SaveFile* file, const ObjectIndex* index)
                : file_(*file)
                , index_(*index)
            {
                roles_.reserve(file->classes.size());
                for (const auto& c : file->classes)
                    roles_.push_back(role_of(c.name));
            }

            [[nodiscard]] std::expected<RideModel, Error> run()
            {
                scan();
                if (failure_)
                    return std::unexpected(*failure_);
                for (const auto& o : file_.objects)
                {
                    const Role r = roles_[o.class_index];
                    if (r == Role::TrackedRide || r == Role::FlatRide || r == Role::Special || r == Role::Gallery)
                        load_ride(&o, r);
                    else if (r == Role::Stall)
                        load_stall(&o);
                    if (failure_)
                        return std::unexpected(*failure_);
                }
                // Who sits where on the tracked rides, each by the attraction and the seat they name.
                std::unordered_map<ObjectId, usize> ride_at;
                for (usize i = 0; i < model_.rides.size(); ++i)
                    ride_at.emplace(model_.rides[i].base.id, i);
                for (const auto& o : file_.objects)
                {
                    if (roles_[o.class_index] != Role::RiderSeat)
                        continue;
                    const auto d = decode(&o);
                    if (!d)
                        return std::unexpected(*failure_);
                    const View f(d->fields);
                    if (const auto at = ride_at.find(f[id::kRiderRide].ref()); at != ride_at.end())
                        model_.rides[at->second].riders.push_back({ .guest = live(f[id::kRider]), .seat = f[id::kRiderSeatIndex].read_i32(-1) });
                }
                model_.orphan_pieces = pieces_.size() > reached_.size() ? pieces_.size() - reached_.size() : 0;
                return std::move(model_);
            }

        private:
            const SaveFile& file_;
            const ObjectIndex& index_;
            std::vector<Role> roles_;
            RideModel model_;
            std::optional<Error> failure_;

            std::unordered_map<ObjectId, PieceRecord> pieces_;
            std::unordered_map<ObjectId, PlatformRecord> platforms_;
            std::unordered_map<ObjectId, i32> queue_tiles_;
            std::unordered_map<ObjectId, usize> segment_owned_;
            std::unordered_set<ObjectId> reached_; // pieces reached by some track
            std::unordered_set<ObjectId> taken_;   // trains, cars, items and extras already attached

            [[nodiscard]] ObjectId live(View v) const
            {
                const ObjectId r = v.ref();
                return (r != 0 && index_.find(r).has_value()) ? r : 0;
            }

            /// Decodes the object with this id when it exists and has the wanted role.
            [[nodiscard]] std::optional<DecodedObject> fetch(ObjectId oid, Role want)
            {
                if (oid == 0)
                    return std::nullopt;
                std::optional<const Object&> o = index_.find(oid);
                if (!o || roles_[o->class_index] != want)
                    return std::nullopt;
                return decode(&*o);
            }

            [[nodiscard]] std::optional<DecodedObject> decode(const Object* o)
            {
                auto d = decode_object(&file_, o);
                if (!d)
                {
                    failure_ = d.error();
                    return std::nullopt;
                }
                return std::move(*d);
            }

            // Pre-pass: pieces, platforms and queue tiles are looked up by id many times.
            void scan()
            {
                for (const auto& o : file_.objects)
                {
                    const Role r = roles_[o.class_index];
                    if (r != Role::Piece && r != Role::Platform && r != Role::QueueTile)
                        continue;
                    auto d = decode(&o);
                    if (!d)
                        return;
                    const View f(d->fields);
                    if (r == Role::Piece)
                    {
                        const View at = f[id::kPlacementField];
                        PieceRecord rec {
                            .piece = {
                                .id = d->id,
                                .symbol = f[id::kPieceSymbol].text(),
                                .asset = live(f[id::kPieceAsset]),
                                .scenery = live(f[id::kPieceScenery]),
                                .tile_x = at[id::kPosX].read_i32(),
                                .tile_z = at[id::kPosZ].read_i32(),
                                .height = at[id::kHeight].read_i32(),
                                .height_adjust = at[id::kHeightAdjust].number(),
                                .direction = static_cast<u8>(at[id::kPieceDirection].integer()),
                                .corner = static_cast<u8>(at[id::kPieceCorner].integer()),
                                .reversed = f[id::kReversed].boolean(),
                                .start_distance = units::Distance { f[id::kStartDistance].number() },
                                .reverse_start_distance = units::Distance { f[id::kStartDistanceBack].number() },
                                .colours = colours_of(f[id::kPieceColours]),
                                .brake_speed = core::none_if_negative(f[id::kPieceBrake].read_i32(-1)),
                                .holding_time = f[id::kPieceHolding].read_i32(0),
                                .speed_class = core::none_if_negative(f[id::kPieceSpeed].read_i32(-1)),
                                .car_turn = static_cast<f32>(f[id::kPieceCarTurn].read_i32(0)),
                                .facing = facing_of(f[id::kPieceSpinLock].number(-1)),
                                .tunnel_light_colour = f[id::kPieceTunnelLights].read_i32(kPaleTunnelLight),
                                .raw_spiral_lift_distance = core::none_if_negative(f[id::kSpiralLift].number(-1)),
                            },
                            .next = f[id::kNext].ref(),
                            .prev = f[id::kPrev].ref(),
                            .segment_ref = f[id::kPieceSegment].ref(),
                            .platform_ref = f[id::kPiecePlatform].ref(),
                        };
                        if (const View arm = f[id::kArmAngles]; arm[id::kArmAnglesSet].boolean())
                        {
                            const auto angles = arm[id::kArmAnglesList].items();
                            std::array<f32, 4> held { };
                            for (usize j = 0; j < held.size() && j < angles.size(); ++j)
                                held[j] = View(angles[j]).number();
                            rec.piece.arm_angles = held;
                        }
                        if (rec.segment_ref != 0)
                            ++segment_owned_[rec.segment_ref];
                        pieces_.emplace(d->id, std::move(rec));
                    }
                    else if (r == Role::Platform)
                    {
                        const View at = f[id::kPlacementField];
                        platforms_.emplace(d->id, PlatformRecord {
                            .platform = {
                                .id = d->id,
                                .tile_x = at[id::kPosX].read_i32(),
                                .tile_z = at[id::kPosZ].read_i32(),
                                .height = at[id::kHeight].read_i32(),
                                .direction = static_cast<u8>(at[id::kPieceDirection].integer()),
                                .corner = static_cast<u8>(at[id::kPieceCorner].integer()),
                                .flags = static_cast<u32>(f[id::kFlags].integer()),
                                .colours = colours_of(f[id::kPieceColours]),
                            },
                            .piece_ref = f[id::kPlatformPiece].ref(),
                        });
                    }
                    else
                    {
                        ++queue_tiles_[f[id::kQueueLineRef].ref()];
                    }
                }
            }

            // ---- attractions ------------------------------------------------------------------------------------

            /// Where the placement record `oid` puts its object; nothing when it is none or carries no position.
            std::optional<PlacementSpot> spot_of(ObjectId oid)
            {
                std::optional<const Object&> o = oid != 0 ? index_.find(oid) : std::nullopt;
                if (!o)
                    return std::nullopt;
                const auto d = decode(&*o);
                if (!d)
                    return std::nullopt;
                const View f(d->fields);
                const View at = f[id::kPlacementField];
                if (!at.present())
                    return std::nullopt;
                return PlacementSpot {
                    .object = live(f[id::kPlacedItem]),
                    .col = at[id::kPosX].read_i32(),
                    .row = at[id::kPosZ].read_i32(),
                    .height = at[id::kHeight].read_i32(),
                    .direction = static_cast<u8>(at[id::kPieceDirection].integer() & 3),
                };
            }

            /// The symbol and overlay of the asset entry `oid`, both empty when it is none.
            std::pair<std::string, std::string> asset_of(ObjectId oid)
            {
                std::optional<const Object&> o = oid != 0 ? index_.find(oid) : std::nullopt;
                if (!o)
                    return { };
                const auto d = decode(&*o);
                if (!d)
                    return { };
                const View f(d->fields);
                return { f[id::kEntrySymbol].text(), f[id::kEntryOverlay].text() };
            }

            AttractionCommon read_common(const DecodedObject* d, std::string_view symbol_key, std::string_view overlay_key)
            {
                const View f(d->fields);
                const ObjectId placement = live(f[id::kPlacement]);
                return AttractionCommon {
                    .id = d->id,
                    .kind_asset = live(f[id::kKindAsset]),
                    .symbol = f[symbol_key].text(),
                    .overlay_path = f[overlay_key].text(),
                    .name = f[id::kName].text(),
                    .state = static_cast<AttractionState>(f[id::kState].read_i32()),
                    .flags = static_cast<u32>(f[id::kFlags].integer()),
                    .build_time = units::Seconds { f[id::kBuildTime].number() },
                    .total_guests = f[id::kTotalGuests].integer(),
                    .total_profit = units::Money { f[id::kTotalProfit].integer() },
                    .running_cost = { f[id::kRunningCost].integer() },
                    .popularity = f[id::kPopularity].number(),
                    .satisfaction = f[id::kSatisfaction].number(),
                    .repair_status = static_cast<RepairStatus>(f[id::kRepair].read_i32()),
                    .time_since_inspection = core::none_if_negative(units::Seconds { f[id::kSinceInspection].number(-1) }),
                    .time_since_breakdown = core::none_if_negative(units::Seconds { f[id::kSinceBreakdown].number(-1) }),
                    .time_since_crash = core::none_if_negative(units::Seconds { f[id::kSinceCrash].number(-1) }),
                    .since_mechanic_sent = { f[id::kSinceMechanicSent].number() },
                    .raw_fixable_flags = f[id::kFixableFlags].read_i32(),
                    .placement = placement,
                    .spot = spot_of(placement),
                    .facing = static_cast<u8>(f[id::kDirection].integer()),
                };
            }

            static std::vector<IntervalStats> read_intervals(View f)
            {
                std::vector<IntervalStats> out;
                for (const auto& item : f[id::kIntervals].items())
                {
                    const View v(item);
                    out.push_back({ v[id::kIntervalGuests].integer(), { v[id::kIntervalIncome].integer() }, { v[id::kIntervalLosses].integer() } });
                }
                return out;
            }

            std::vector<ThoughtEntry> read_thoughts(View f)
            {
                std::vector<ThoughtEntry> out;
                for (const auto& item : f[id::kThoughts].items())
                {
                    const View v(item);
                    const ObjectId guest = live(v[id::kThoughtGuest]);
                    if (guest == 0)
                        continue; // empty or stale slot
                    out.push_back({ guest, v[id::kThoughtId].read_i32(), v[id::kThoughtTime].number(), v[id::kThoughtVariant].integer(), live(v[id::kThoughtAbout]) });
                }
                return out;
            }

            static TestResults read_results(View r)
            {
                const auto corners = [](View c) { return std::array<i32, 4> { c[id::kCorner90].read_i32(), c[id::kCorner180].read_i32(), c[id::kCorner270].read_i32(), c[id::kCorner360].read_i32() }; };
                TestResults t {
                    .max_speed = r[id::kMaxSpeed].number(),
                    .average_speed = r[id::kAverageSpeed].number(),
                    .ride_time = { r[id::kRideTime].number() },
                    .ride_length = { r[id::kRideLength].number() },
                    .max_positive_vertical = r[id::kMaxPositiveG].number(),
                    .max_negative_vertical = r[id::kMaxNegativeG].number(),
                    .max_lateral = r[id::kMaxLateralG].number(),
                    .air_time = { r[id::kAirTime].number() },
                    .drop_count = r[id::kDrops].read_i32(),
                    .highest_drop = { r[id::kHighestDrop].number() },
                    .inversion_count = r[id::kInversions].read_i32(),
                    .lift_hill_count = r[id::kLiftHills].read_i32(),
                    .corners_flat = corners(r[id::kCorners]),
                    .corners_banked = corners(r[id::kBankedCorners]),
                    .corners_sloped = corners(r[id::kSlopedCorners]),
                };
                for (usize i = 0; i < 7; ++i)
                    t.special_sections[i] = r[id::kSections][id::kSectionNames[i]].read_i32();
                t.valid = (r[id::kValid].integer() & 1) != 0; // upper bytes are uninitialised memory
                return t;
            }

            static std::vector<f32> read_graph(View g)
            {
                const auto fl = g[id::kGraphValues].floats();
                auto out = fl | std::ranges::to<std::vector<f32>>();
                for (auto& x : out)
                {
                    if (!std::isfinite(x) || std::fabs(x) > kFloatLimit)
                        x = 0;
                }
                return out;
            }

            std::vector<ObjectId> live_list(View list)
            {
                std::vector<ObjectId> out;
                for (const auto& item : list.items())
                    out.push_back(live(View(item)));
                return out;
            }

            void read_stations(Ride* ride, View f)
            {
                View list = f[id::kStations];
                std::optional<DecodedObject> holder;
                if (const ObjectId h = f[id::kStationHolderRef].ref(); h != 0)
                {
                    holder = fetch(h, Role::StationHolder);
                    if (holder)
                        list = View(holder->fields)[id::kStations];
                }
                for (const auto& item : list.items())
                {
                    const View v(item);
                    const ObjectId entrance = live(v[id::kEntrance]);
                    const ObjectId exit = live(v[id::kExit]);
                    Station s {
                        .entrance = entrance,
                        .exit = exit,
                        .entrance_spot = spot_of(entrance),
                        .exit_spot = spot_of(exit),
                        .entrance_timer = v[id::kEntranceTimer].number(),
                        .exit_timer = v[id::kExitTimer].number(),
                        .queue_time = units::Seconds { v[id::kQueueTime].number() },
                        .queue = live_list(v[id::kQueueGuests]),
                    };
                    std::erase(s.queue, ObjectId { 0 });
                    if (auto q = fetch(v[id::kQueueLineRef].ref(), Role::QueueLine))
                    {
                        s.queue_line = q->id;
                        s.queue_size = View(q->fields)[id::kQueueSize].read_i32();
                        if (const auto it = queue_tiles_.find(q->id); it != queue_tiles_.end())
                            s.queue_tiles = it->second;
                        if (s.queue_size != s.queue_tiles)
                            ++model_.diagnostics.queue_size_mismatch;
                    }
                    ride->stations.push_back(s);
                }
            }

            void read_ride_common(Ride* ride, const DecodedObject* d)
            {
                const View f(d->fields);
                ride->mode = static_cast<OperatingMode>(f[id::kOpMode].read_i32());
                ride->ticket_price = units::Money { f[id::kTicket].integer() };
                ride->music = f[id::kMusic].text();
                ride->intervals = read_intervals(f);
                ride->thoughts = read_thoughts(f);

                if (const View a = f[id::kAssessment]; a[id::kAssessValid].boolean())
                {
                    const auto r = a[id::kAssessRatings].floats();
                    const auto at = [&](usize i) {
                        const f32 x = i < r.size() ? r[i] : 0;
                        return (std::isfinite(x) && std::fabs(x) <= kFloatLimit) ? x : 0.0f;
                    };
                    ride->assessment = Assessment {
                        .valid = true,
                        .excitement = at(0),
                        .intensity = at(1),
                        .nausea = at(2),
                        .reliability_base = a[id::kAssessReliability].number(),
                        .under_cover = { a[id::kAssessCover].number() },
                        .value = a[id::kAssessValue].number(),
                    };
                }

                const View testing = f[id::kStats][id::kTesting];
                if (testing[id::kResultsCurrent].present())
                    ride->stats.current_lap = read_results(testing[id::kResultsCurrent]);
                if (testing[id::kResultsSaved].present())
                    ride->stats.last_lap = read_results(testing[id::kResultsSaved]);
                if (testing[id::kResultsCombined].present())
                    ride->stats.combined = read_results(testing[id::kResultsCombined]);

                ride->graphs = RideGraphs {
                    .speed = read_graph(f[id::kGraphSpeed]),
                    .acceleration = read_graph(f[id::kGraphAccel]),
                    .altitude = read_graph(f[id::kGraphAltitude]),
                    .vertical_g = read_graph(f[id::kGraphVertical]),
                    .lateral_g = read_graph(f[id::kGraphLateral]),
                };

                ride->breakdown = Breakdown {
                    .current = static_cast<BreakdownKind>(f[id::kBreakdownType].read_i32()),
                    .last = static_cast<BreakdownKind>(f[id::kLastBreakdownType].read_i32()),
                    .station = core::none_if_negative(f[id::kBreakdownStation].read_i32(-1)),
                    .train = core::none_if_negative(f[id::kBreakdownTrain].read_i32(-1)),
                    .car = core::none_if_negative(f[id::kBreakdownCar].read_i32(-1)),
                    .seat = core::none_if_negative(f[id::kBreakdownSeat].read_i32(-1)),
                    .inspection_interval = f[id::kInspectionInterval].read_i32(),
                    .reliability = f[id::kReliability].number(100),
                };
                // A ride counts whole minutes since its inspection beside the seconds, and the two agree to the minute
                // but where the seconds were set back without the minutes (every ride of one park): the minutes win.
                if (const f32 minutes = f[id::kInspectionMinutes].number(); ride->base.time_since_inspection && minutes > 0)
                {
                    constexpr f32 kMinute = units::kHour.value / 60;
                    ride->base.time_since_inspection->value = std::max(ride->base.time_since_inspection->value, minutes * kMinute);
                }
                Breakdown& b = ride->breakdown;
                if (f[id::kDowntimePercent].present())
                    b.saved_downtime_percent = std::clamp(f[id::kDowntimePercent].number(), 0.0f, 100.0f);
                usize i = 0;
                for (const auto& item : f[id::kDowntime].items())
                {
                    if (i >= b.downtime_windows.size())
                        break;
                    const i64 w = View(item).integer();
                    b.downtime_windows[i++] = static_cast<u8>(w < 0 ? 0 : (w > 20 ? 20 : w));
                }

                ride->options = OperatingOptions {
                    .block_sectioned = f[id::kBlockSectioned].boolean(),
                    .sync_trains = f[id::kSyncTrains].boolean(),
                    .leave_if_other_train_enters_station = f[id::kLeaveIfEnters].boolean(),
                    .min_wait = core::none_if_negative(f[id::kMinWait].read_i32(-1)),
                    .max_wait = core::none_if_negative(f[id::kMaxWait].read_i32(-1)),
                    .wait_for_load = f[id::kWaitForLoad].read_i32(4),
                    .launch_speed = { f[id::kLaunchSpeed].number() },
                    .lift_speed = { f[id::kLiftSpeed].number() },
                    .brake_speed = { f[id::kBrakeSpeed].number() },
                    .block_brake_off_speed = { f[id::kBlockBrakeOff].number() },
                    .fixed_speed = core::none_if_negative(units::Pace { f[id::kFixedSpeed].number(-1) }),
                    .circuits = f[id::kCircuitsRun].read_i32(1),
                    .low_friction = f[id::kFriction].number(1) < 1, // Ticked, the ride window sets kLowFriction
                    .departure_interval = core::none_if_negative(f[id::kDepartureInterval].read_i32(-1)),
                };

                ride->race = RaceState {
                    .in_progress = f[id::kRaceInProgress].boolean(),
                    .over = f[id::kRaceOver].boolean(),
                    .winner = core::none_if_negative(f[id::kRaceWinner].read_i32(-1)),
                    .seconds_since_end = f[id::kRaceSince].number(),
                };

                ride->car_colours = colours_of(f[id::kCarColours]);
                ride->fence_colours = colours_of(f[id::kFenceColours]);
                ride->queue_colours = colours_of(f[id::kQueueColours]);
                ride->fence = live(f[id::kFence]);
                ride->override_fence = live(f[id::kOverrideFence]);
                std::tie(ride->fence_symbol, ride->fence_overlay) = asset_of(ride->fence);
                std::tie(ride->override_fence_symbol, ride->override_fence_overlay) = asset_of(ride->override_fence);
                ride->platform_style = f[id::kPlatformStyle].text();
                ride->platform_type = f[id::kPlatformType].text();
                read_stations(ride, f);
            }

            void load_ride(const Object* obj, Role role)
            {
                auto d = decode(obj);
                if (!d)
                    return;
                const View f(d->fields);
                Ride ride;
                switch (role)
                {
                    case Role::TrackedRide:
                        ride.kind = RideKind::Tracked;
                        ride.base = read_common(&*d, id::kTrackedSymbol, id::kTrackedOverlay);
                        break;
                    case Role::FlatRide:
                        ride.kind = RideKind::Flat;
                        ride.base = read_common(&*d, id::kFlatSymbol, id::kFlatOverlay);
                        break;
                    case Role::Gallery:
                    {
                        ride.kind = RideKind::Gallery;
                        ride.base = read_common(&*d, id::kSpecialSymbol, id::kSpecialOverlay);
                        std::tie(ride.base.symbol, ride.base.overlay_path) = asset_of(ride.base.kind_asset);
                        for (const auto& item : f[id::kGalleryPanels].items())
                            if (const ObjectId placement = View(item).ref(); placement != 0)
                                if (const auto spot = spot_of(placement))
                                    ride.panels.push_back({ placement, *spot });
                        if (!ride.panels.empty())
                        {
                            ride.base.placement = ride.panels.front().placement;
                            ride.base.spot = ride.panels.front().spot;
                        }
                        if (const std::optional<const Object&> fence = index_.find(live(f[id::kGalleryFence])))
                            if (const auto e = decode(&*fence))
                                ride.gallery_fence = View(e->fields)[id::kGalleryFenceName].text();
                        break;
                    }
                    default:
                        ride.kind = RideKind::Special;
                        ride.base = read_common(&*d, id::kSpecialSymbol, id::kSpecialOverlay);
                        break;
                }
                read_ride_common(&ride, &*d);

                if (role == Role::TrackedRide)
                {
                    ride.train_count = core::none_if_negative(f[id::kTrainCount].read_i32(-1));
                    ride.cars_per_train = core::none_if_negative(f[id::kCarsPerTrain].read_i32(-1));
                    ride.train_selection = f[id::kTrainSelection].read_i32();
                    for (const auto& item : f[id::kSeats].items())
                    {
                        const View v(item);
                        ride.seats.push_back({ v[id::kSeatCar].read_i32(), v[id::kSeatSeat].read_i32(), v[id::kSeatTrain].read_i32() });
                    }
                    ride.block_sections = live_list(f[id::kBlockSections]);
                    for (const auto& item : f[id::kSortedTrains].items())
                        ride.sorted_trains.push_back(View(item).read_i32());
                    ride.cable_lift_trains = live_list(f[id::kCableLift]);
                    ride.thrill_lift_trains = live_list(f[id::kThrillLift]);
                    ride.reverse_cable_lift_trains = live_list(f[id::kReverseCableLift]);
                    if (f[id::kCarLights].present())
                        ride.car_light_colours = colours_of(f[id::kCarLights]);

                    ride.track_id = live(f[id::kTrack_]);
                    if (auto t = fetch(ride.track_id, Role::Track))
                    {
                        ride.track = build_track(&*t);
                        if (ride.track->ride != ride.base.id)
                            ++model_.diagnostics.track_back_link_mismatch;
                    }
                    else
                    {
                        ++model_.diagnostics.unresolved_tracks;
                    }
                    load_trains(&ride, f);
                }
                else if (role == Role::FlatRide)
                {
                    ride.ride_state = f[id::kRideState].read_i32();
                    ride.state_time = units::Seconds { std::max(f[id::kRideStateTime].number(), 0.0f) };
                    ride.people_on_ride = f[id::kPeopleOnRide].read_i32();
                    ride.loop_count = f[id::kLoops].read_i32();
                }
                else
                {
                    if (role == Role::Gallery)
                        ride.breakdown.inspection_interval = f[id::kGalleryInspectEvery].read_i32();
                    ride.total_withdrawn = units::Money { f[id::kTotalWithdrawn].integer() };
                    ride.average_withdrawn = units::Money { f[id::kAverageWithdrawn].integer() };
                }
                model_.rides.push_back(std::move(ride));
            }

            // ---- track ------------------------------------------------------------------------------------------

            Track build_track(const DecodedObject* d)
            {
                const View f(d->fields);
                Track t {
                    .id = d->id,
                    .ride = live(f[id::kTrackRide]),
                    .facing = static_cast<u8>(f[id::kDirection].integer()),
                    .prototype = f[id::kPrototype].boolean(),
                    .colours = colours_of(f[id::kTrackColours]),
                    .tunnel_light = static_cast<u8>(f[id::kTunnelLight].integer()),
                };

                const ObjectId last_segment = f[id::kLastSegment].ref();
                ObjectId seg_id = f[id::kFirstSegment].ref();
                std::unordered_set<ObjectId> seen_segments;
                bool reached_last_segment = false;
                ObjectId last_piece_id = 0, first_piece_id = 0;
                while (seg_id != 0)
                {
                    if (!seen_segments.insert(seg_id).second)
                    {
                        t.truncated = true;
                        break;
                    }
                    auto s = fetch(seg_id, Role::Segment);
                    if (!s)
                    {
                        t.truncated = true;
                        break;
                    }
                    const View sf(s->fields);
                    TrackSegment seg {
                        .id = seg_id,
                        .first_piece = t.pieces.size(),
                    };
                    if (const auto it = segment_owned_.find(seg_id); it != segment_owned_.end())
                        seg.owned_pieces = it->second;
                    const u32 seg_index = static_cast<u32>(t.segments.size());
                    const ObjectId seg_last = sf[id::kLastPiece].ref();
                    ObjectId p = sf[id::kFirstPiece].ref();
                    while (p != 0)
                    {
                        const auto it = pieces_.find(p);
                        if (it == pieces_.end() || reached_.contains(p))
                        {
                            t.truncated = true;
                            break;
                        }
                        reached_.insert(p);
                        TrackPiece piece = it->second.piece;
                        piece.segment = seg_index;
                        if (it->second.segment_ref != seg_id)
                            ++model_.diagnostics.piece_segment_mismatch;
                        if (const auto pl = platforms_.find(it->second.platform_ref); pl != platforms_.end())
                        {
                            piece.platform = pl->second.platform;
                            if (pl->second.piece_ref != p)
                                ++model_.diagnostics.platform_back_link_mismatch;
                        }
                        if (t.pieces.empty())
                            first_piece_id = p;
                        last_piece_id = p;
                        t.pieces.push_back(std::move(piece));
                        if (p == seg_last)
                            break;
                        p = it->second.next;
                        if (p == 0)
                            t.truncated = true;
                    }
                    seg.piece_count = t.pieces.size() - seg.first_piece;
                    if (seg.piece_count > 0 && !t.truncated)
                    {
                        const PieceRecord& sfirst = pieces_.at(t.pieces[seg.first_piece].id);
                        const ObjectId slast = t.pieces.back().id;
                        seg.closed = pieces_.at(slast).next == t.pieces[seg.first_piece].id && sfirst.prev == slast;
                    }
                    if (seg.piece_count != seg.owned_pieces)
                        ++model_.diagnostics.segment_piece_mismatch;
                    t.segments.push_back(seg);
                    if (t.truncated)
                        break;
                    if (seg_id == last_segment)
                    {
                        reached_last_segment = true;
                        break;
                    }
                    seg_id = sf[id::kNextSegment].ref();
                }
                if (!reached_last_segment && last_segment != 0)
                    t.truncated = true;

                if (!t.pieces.empty())
                {
                    const PieceRecord& first = pieces_.at(first_piece_id);
                    const PieceRecord& last = pieces_.at(last_piece_id);
                    bool all_closed = !t.segments.empty();
                    for (const auto& sg : t.segments)
                        all_closed = all_closed && sg.closed;
                    t.circuit = !t.truncated && ((last.next == first_piece_id && first.prev == last_piece_id) || all_closed);
                    if (!t.circuit && !t.truncated && (pieces_.contains(last.next) || pieces_.contains(first.prev)))
                        ++model_.diagnostics.open_ends_with_live_link;
                }
                if (t.truncated)
                    ++model_.diagnostics.truncated_tracks;
                return t;
            }

            // ---- trains and cars --------------------------------------------------------------------------------

            void load_trains(Ride* ride, View f)
            {
                i32 position = 0;
                for (const auto& item : f[id::kTrains].items())
                {
                    const i32 at = position++;
                    const ObjectId tid = View(item).ref();
                    if (tid == 0)
                        continue;
                    if (!taken_.insert(tid).second)
                    {
                        ++model_.diagnostics.duplicate_refs;
                        continue;
                    }
                    auto d = fetch(tid, Role::Train);
                    if (!d)
                    {
                        ++model_.diagnostics.unresolved_trains;
                        continue;
                    }
                    const View tf(d->fields);
                    Train t {
                        .id = d->id,
                        .ride = tf[id::kTrainRide].ref(),
                        .index = tf[id::kWhichTrain].read_i32(),
                        .state = static_cast<TrainState>(tf[id::kState].read_i32()),
                        .state_time = units::Seconds { tf[id::kStateTime].number() },
                        .front_piece = live(tf[id::kFrontPiece]),
                        .rear_piece = live(tf[id::kRearPiece]),
                        .distance = { tf[id::kDistance].number() },
                        .speed = { tf[id::kSpeed].number() },
                        .acceleration = tf[id::kAccel].number(),
                        .station = core::none_if_negative(tf[id::kStation].read_i32(-1)),
                        .start_station = core::none_if_negative(tf[id::kStartStation].read_i32(-1)),
                        .current_station = core::none_if_negative(tf[id::kOnStation].read_i32(-1)),
                        .lap_count = tf[id::kCircuits].read_i32(),
                        .shuttle_direction = tf[id::kShuttle].read_i32(),
                        .static_friction = tf[id::kStaticFriction].number(),
                        .dynamic_friction = tf[id::kDynamicFriction].number(),
                        .mass = tf[id::kMass].number(),
                        .length = { tf[id::kLength].number() },
                        .symbol = tf[id::kTrainSymbol].text(),
                        .overlay_path = tf[id::kTrainOverlay].text(),
                        .raw_flags = static_cast<u32>(tf[id::kFlags].integer()),
                        .raw_reversed = tf[id::kReversed].boolean(),
                        .raw_car_variant = tf[id::kCarVariant].read_i32(),
                    };
                    // Out on the water, its sailing; in any other state those fields hold leftovers.
                    if (t.state == TrainState::Roaming || t.state == TrainState::Returning)
                    {
                        const auto vec3 = [](View v) {
                            std::array<f32, 3> out { };
                            if (const auto f = v.floats(); f.size() == 3)
                                for (usize i = 0; i < 3; ++i)
                                    out[i] = (std::isfinite(f[i]) && std::fabs(f[i]) <= kFloatLimit) ? f[i] : 0.0f;
                            return out;
                        };
                        Train::OffTrack off { .position = vec3(tf[id::kOffTrackPosition]), .turn = vec3(tf[id::kOffTrackOrient]), .on_mark = { std::max(tf[id::kOffTrackOnMark].number(), 0.0f) }, .back_on = vec3(tf[id::kOffTrackBackOn]) };
                        // The marks it has passed stay listed before the next; none next (65535) when it has none.
                        const View marks = tf[id::kOffTrackMarks];
                        const auto points = marks[id::kMarksPoints].items();
                        for (usize k = static_cast<usize>(marks[id::kMarksNext].read_i32(0xffff)); k < points.size(); ++k)
                            off.marks.push_back(vec3(View(points[k])));
                        t.off_track = std::move(off);
                    }
                    if (const View racing = tf[id::kRacing]; racing[id::kIsRacing].boolean())
                        t.racing = Train::Racing {
                            .top = { racing[id::kTopSpeed].number() },
                            .speeding = { racing[id::kRacingAccel].number() },
                            .braking = { racing[id::kRacingDecel].number() },
                            .lane = std::clamp(racing[id::kLanePosition].number(), 0.0f, 1.0f),
                            .lane_state = racing[id::kLaneState].read_i32(),
                            .lane_changes = racing[id::kLaneChange].number(),
                            .apex = racing[id::kApex].number(),
                            .corner_slowing = racing[id::kSlowOnCorner].number(1),
                            .coming_in_row = racing[id::kRowDecided].boolean() ? std::optional<u8>(racing[id::kWantsLeftRow].boolean() ? 0 : 1) : std::nullopt,
                            .raw_slow_on_corner_timer = racing[id::kSlowOnCornerTimer].number(),
                            .raw_stationary_timer = racing[id::kStationaryTimer].number(),
                        };
                    if (const View wide = tf[id::kWideWater]; wide[id::kWideWaterOn].boolean())
                    {
                        std::array<f32, 6> kept { };
                        for (usize i = 0; i < kept.size(); ++i)
                            kept[i] = wide[id::kWideWaterParts[i]].number();
                        t.raw_wide_water = kept;
                    }
                    if (t.ride != ride->base.id)
                        ++model_.diagnostics.train_back_link_mismatch;
                    if (t.index != at)
                        ++model_.diagnostics.train_index_mismatch;

                    const auto car_list = tf[id::kCars].items();
                    i32 cpos = 0;
                    for (const auto& citem : car_list)
                    {
                        const i32 cat = cpos++;
                        const ObjectId cid = View(citem).ref();
                        if (cid == 0)
                            continue;
                        if (!taken_.insert(cid).second)
                        {
                            ++model_.diagnostics.duplicate_refs;
                            continue;
                        }
                        auto c = fetch(cid, Role::Car);
                        if (!c)
                        {
                            ++model_.diagnostics.unresolved_cars;
                            continue;
                        }
                        const View cf(c->fields);
                        const View st = cf[id::kCarStats];
                        const auto pos = st[id::kStatPos].floats();
                        Car car {
                            .id = c->id,
                            .index = cf[id::kWhichCar].read_i32(),
                            .car_count = cf[id::kCarCount].read_i32(),
                            .design_slot = cf[id::kCarSlot].read_i32(),
                            .state = static_cast<CarState>(cf[id::kState].read_i32()),
                            .passengers = cf[id::kPeeps].read_i32(),
                            .crash = static_cast<CarCrash>(cf[id::kCrash].read_i32()),
                            .distance = { st[id::kDistance].number() },
                            .speed = { st[id::kSpeed].number() },
                            .length = { st[id::kLength].number() },
                            .mass = st[id::kMass].number(),
                            .reversed = st[id::kReversed].boolean(),
                            .front_wheel_distance = cf[id::kFrontWheel].number(),
                            .rear_wheel_distance = cf[id::kRearWheel].number(),
                            .position_valid = st[id::kStatPosValid].boolean() && pos.size() == 3,
                            .front_piece = live(st[id::kStatPiece]),
                            .rear_piece = live(st[id::kRearPiece]),
                            .raw_flags = static_cast<u32>(cf[id::kFlags].integer()),
                        };
                        if (car.position_valid)
                        {
                            for (usize i = 0; i < 3; ++i)
                            {
                                car.position[i] = (std::isfinite(pos[i]) && std::fabs(pos[i]) <= kFloatLimit) ? pos[i] : 0.0f;
                            }
                        }
                        const auto vec3 = [](View v) {
                            std::array<f32, 3> out { };
                            if (const auto f = v.floats(); f.size() == 3)
                                for (usize i = 0; i < 3; ++i)
                                    out[i] = (std::isfinite(f[i]) && std::fabs(f[i]) <= kFloatLimit) ? f[i] : 0.0f;
                            return out;
                        };
                        car.orientation = vec3(st[id::kStatOrient]);
                        car.raw_water_waves = vec3(cf[id::kWaterWaves]);
                        // Read on every car, though only a thrown one keeps it.
                        const Car::Wreck wreck { .position = vec3(cf[id::kWreckPos]), .velocity = vec3(cf[id::kWreckVelocity]), .spin = vec3(cf[id::kWreckSpin]), .left = { std::max(cf[id::kWreckLeft].number(), 0.0f) }, .landings = cf[id::kWreckLandings].read_i32() };
                        if (car.crash == CarCrash::Flying || car.crash == CarCrash::Burning)
                            car.wreck = wreck;
                        if (cf[id::kCarTrain].ref() != t.id)
                            ++model_.diagnostics.car_back_link_mismatch;
                        if (car.index != cat)
                            ++model_.diagnostics.car_index_mismatch;
                        if (static_cast<usize>(car.car_count) != car_list.size())
                            ++model_.diagnostics.car_count_mismatch;
                        t.cars.push_back(car);
                    }
                    ride->trains.push_back(std::move(t));
                }
            }

            // ---- stalls -----------------------------------------------------------------------------------------

            void load_stall(const Object* obj)
            {
                auto d = decode(obj);
                if (!d)
                    return;
                const View f(d->fields);
                Stall s {
                    .base = read_common(&*d, id::kStallSymbol, id::kStallOverlay),
                    .intervals = read_intervals(f),
                    .thoughts = read_thoughts(f),
                    .sync = f[id::kSyncStalls].boolean(),
                };
                std::tie(s.sells_as, s.sells_as_overlay) = asset_of(live(f[id::kSellsAs]));
                if (!s.sells_as.empty())
                    s.sells_as += ":sta";
                for (const auto& item : f[id::kShopItems].items())
                {
                    const ObjectId iid = View(item).ref();
                    if (iid == 0)
                        continue;
                    if (!taken_.insert(iid).second)
                    {
                        ++model_.diagnostics.duplicate_refs;
                        continue;
                    }
                    auto it = fetch(iid, Role::ShopItem);
                    if (!it)
                    {
                        ++model_.diagnostics.unresolved_items;
                        continue;
                    }
                    const View v(it->fields);
                    StallItem si {
                        .id = it->id,
                        .item_asset = live(v[id::kItemAsset]),
                        .price = { v[id::kPrice].integer() },
                        .total_sold = v[id::kSold].integer(),
                        .name = v[id::kName].text(),
                        .stall = v[id::kItemStall].ref(),
                        .sale_item = live(v[id::kSaleItem]),
                        .colours = { static_cast<u8>(v[id::kItemColours[0]].integer()), static_cast<u8>(v[id::kItemColours[1]].integer()), static_cast<u8>(v[id::kItemColours[2]].integer()) },
                        .extras = static_cast<u32>(v[id::kItemExtras].integer()),
                    };
                    for (const auto& stock : v[id::kStockBySex].items())
                    {
                        const View sv(stock);
                        StockForSex& by_sex = si.stock_by_sex.emplace_back(StockForSex { .sex = sv[id::kStockSex].read_i32() });
                        for (const auto& flag : sv[id::kStockList].items())
                            by_sex.available.push_back(View(flag).boolean());
                    }
                    if (std::optional<const Object&> kind = si.item_asset != 0 ? index_.find(si.item_asset) : std::nullopt)
                        if (auto k = decode(&*kind))
                            si.kind_symbol = View(k->fields)[id::kItemKindSymbol].text();
                    if (si.stall != s.base.id)
                        ++model_.diagnostics.item_back_link_mismatch;
                    s.items.push_back(std::move(si));
                }
                for (const auto& item : f[id::kShopExtras].items())
                {
                    const ObjectId eid = View(item).ref();
                    if (eid == 0)
                        continue;
                    if (!taken_.insert(eid).second)
                    {
                        ++model_.diagnostics.duplicate_refs;
                        continue;
                    }
                    auto ex = fetch(eid, Role::ShopExtra);
                    if (!ex)
                    {
                        ++model_.diagnostics.unresolved_items;
                        continue;
                    }
                    const View v(ex->fields);
                    StallExtra se { .id = ex->id, .extra_asset = live(v[id::kItemAsset]), .level = v[id::kExtraSetting].read_i32() };
                    if (std::optional<const Object&> kind = se.extra_asset != 0 ? index_.find(se.extra_asset) : std::nullopt)
                        if (auto k = decode(&*kind))
                            se.kind_symbol = View(k->fields)[id::kItemKindSymbol].text();
                    s.extras.push_back(std::move(se));
                }
                model_.stalls.push_back(std::move(s));
            }
        };

    } // namespace

    f32 Breakdown::downtime_percent() const noexcept
    {
        if (saved_downtime_percent)
            return *saved_downtime_percent;
        i32 sum = 0;
        for (const auto w : downtime_windows)
            sum += w;
        return static_cast<f32>(sum) * 100.0f / 160.0f;
    }

    std::expected<std::vector<RideShow>, Error> load_shows(const SaveFile* file, const ObjectIndex* index)
    {
        const auto decoded = [&](const Object& o, std::string_view kind) -> std::expected<std::optional<DecodedObject>, Error> {
            if (o.class_index >= file->classes.size() || file->classes[o.class_index].name != kind)
                return std::nullopt;
            return decode_object(file, &o);
        };
        std::vector<RideShow> shows;
        for (const Object& o : file->objects)
        {
            auto show = decoded(o, id::kShow);
            if (!show)
                return std::unexpected(show.error());
            if (!*show)
                continue;
            const View f((*show)->fields);
            RideShow out { .ride = f[id::kShowRide].ref(), .tricks = { }, .order = { } };
            // The show's tricks are its known tricks, by id.
            std::vector<ObjectId> known;
            for (const Value& item : f[id::kShowTricks].items())
            {
                const auto trick = index->find(View(item).ref());
                if (!trick)
                    continue;
                auto t = decoded(*trick, id::kTrick);
                if (!t)
                    return std::unexpected(t.error());
                if (!*t)
                    continue;
                const View tf((*t)->fields);
                known.push_back(View(item).ref());
                out.tricks.push_back({ .name = tf[id::kTrickName].text(), .seconds = std::max(tf[id::kTrickSeconds].number(), 0.0f), .hidden = tf[id::kTrickHidden].boolean(), .available = tf[id::kTrickAvailable].boolean(), .invented = tf[id::kTrickInvented].boolean() });
            }
            for (const Value& item : f[id::kShowOrder].items())
                if (const auto at = std::ranges::find(known, View(item).ref()); at != known.end())
                    out.order.push_back(static_cast<u32>(at - known.begin()));
            if (out.ride != 0 && !out.tricks.empty())
                shows.push_back(std::move(out));
        }
        return shows;
    }

    std::expected<RideModel, Error> load_rides(const SaveFile* file, const ObjectIndex* index)
    {
        return Loader(file, index).run();
    }

} // namespace rct3::save::model
