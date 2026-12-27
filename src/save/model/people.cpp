// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/people.hpp"

#include "core/minus_one.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace rct3::save::model
{

    namespace
    {

        // ---- Format identifiers the loader keys on. Class names first, then attribute names. ----
        namespace cls
        {
            constexpr std::string_view guest = "Guest";
            constexpr std::string_view handyman = "Handyman";
            constexpr std::string_view mechanic = "Mechanic";
            constexpr std::string_view security_guard = "SecurityGuard";
            constexpr std::string_view entertainer = "Entertainer";
            constexpr std::string_view vendor = "Vendor";
            constexpr std::string_view animal_keeper = "AnimalKeeper";
            constexpr std::string_view life_guard = "LifeGuard";
            constexpr std::string_view park_inspector = "ParkInspector";
            constexpr std::string_view duck = "Duck";
            constexpr std::string_view seagull = "Seagull";
            constexpr std::string_view fish = "Fish";
            constexpr std::string_view wild_animal = "WildAnimal";
            constexpr std::string_view group = "GuestGroup";
            constexpr std::string_view hand_hold_route = "HoldHandsRouteController";
            constexpr std::string_view player_family = "AvatarDatabaseEntry";
            constexpr std::string_view objects_seen = "PersistentObjectsSeen";
            constexpr std::string_view holder = "GuestHolders";
            constexpr std::string_view carried = "CarriedItemInstance";
            constexpr std::string_view shop_item = "ShopItemInstance";
            constexpr std::string_view shop_extra = "ShopExtraInstance";
            constexpr std::string_view litter = "Litter";
            constexpr std::string_view part_group = "PPGDatabaseEntry";
            constexpr std::string_view passport = "GlobalPassportData";
            constexpr std::string_view animal_house = "AnimalShelter";
            constexpr std::string_view family_member = "WildAnimalFamilyMember";
        } // namespace cls

        namespace at
        {
            // person
            constexpr std::string_view world_matrix = "WorldMatrix";
            constexpr std::string_view path_offset = "PathOffset";
            constexpr std::string_view facing_angle = "FacingAngle";
            constexpr std::string_view anim_type = "AnimType";
            constexpr std::string_view current_walk_anim = "CurrentWalkAnim";
            constexpr std::string_view idle_anim = "IdleAnim";
            constexpr std::string_view alternate_walk_anim = "AlternateWalkingAnim";
            constexpr std::string_view anim_time = "AnimTime";
            constexpr std::string_view anim_speed = "AnimSpeed";
            constexpr std::string_view move_speed = "MoveSpeed";
            constexpr std::string_view state = "State";
            constexpr std::string_view sub_state = "SubState";
            constexpr std::string_view state_target = "StateTarget";
            constexpr std::string_view decide_time = "DecideTime";
            constexpr std::string_view route_controller = "RouteController";
            constexpr std::string_view name = "NameS";
            constexpr std::string_view start_date = "StartDate";
            constexpr std::string_view head_group = "HeadPartGroup";
            constexpr std::string_view body_group = "BodyPartGroup";
            constexpr std::string_view legs_group = "LegsPartGroup";
            constexpr std::string_view swim_body_group = "SwimSuitBodyPartGroup";
            constexpr std::string_view swim_legs_group = "SwimSuitLegsPartGroup";
            constexpr std::string_view skin_palette = "SkinPalette";
            constexpr std::string_view upper_palette = "UpperClothingPalette";
            constexpr std::string_view lower_palette = "LowerClothingPalette";
            constexpr std::string_view upper_swim_palette = "UpperSwimSuitPalette";
            constexpr std::string_view lower_swim_palette = "LowerSwimSuitPalette";
            constexpr std::string_view head_optionals = "HeadOptionals";
            constexpr std::string_view body_optionals = "BodyOptionals";
            constexpr std::string_view legs_optionals = "LegsOptionals";
            constexpr std::string_view person_type = "PersonType";
            constexpr std::string_view sub_type = "SubType";
            constexpr std::string_view level_of_detail = "LevelOfDetail";
            constexpr std::string_view use_swim_suit = "UseSwimSuit";
            constexpr std::string_view recent_thoughts = "RecentThoughts";
            constexpr std::string_view thought_about = "About";
            constexpr std::string_view thought_person = "GuestReference";
            constexpr std::string_view thought_id = "Thought";
            constexpr std::string_view thought_time = "Time";
            constexpr std::string_view thought_variant = "Variant";
            constexpr std::string_view attractions_visited = "AttractionsVisited";
            constexpr std::string_view attraction_info = "AttractionPersonInfo";
            constexpr std::string_view look_type = "LookAtType";
            constexpr std::string_view look_target = "LookAtTarget";
            constexpr std::string_view look_extra = "LookAtExtra";
            constexpr std::string_view look_h = "LookAtH";
            constexpr std::string_view look_v = "LookAtV";
            constexpr std::string_view look_dist = "LookAtDist";
            constexpr std::string_view holders = "MyHolders";
            constexpr std::string_view rendering = "Rendering";
            constexpr std::string_view time_to_next_think = "TimeToNextThink";
            constexpr std::string_view thinks_to_big = "ThinksToNextBigThink";
            constexpr std::string_view thoughts_to_console = "ThoughtsToConsole";
            constexpr std::string_view highlight = "DoAvatarStyleHighlight";
            constexpr std::string_view avg_tile_col = "AvgTileCol";
            constexpr std::string_view avg_tile_row = "AvgTileRow";
            constexpr std::string_view avg_tile_steps = "AvgTileCounter";
            constexpr std::string_view on_ride_time = "OnRideTime";
            constexpr std::string_view attraction_entry_index = "AttractionEntryIndex";
            constexpr std::string_view transport_way_points = "TransportWayPoints";
            constexpr std::string_view way_point_target = "Target";
            constexpr std::string_view way_point_entry = "EntryIndex";
            constexpr std::string_view way_point_exit = "ExitIndex";
            constexpr std::string_view queueing_force_get_on = "QueueingForceGetOn";
            constexpr std::string_view perform_interrupt = "PerformInterupt";
            // guest
            constexpr std::string_view cash = "CashInfo";
            constexpr std::string_view atm_cash = "ATMCash";
            constexpr std::string_view current_cash = "CurrentCash";
            constexpr std::string_view spent_drink = "SpentOnDrink";
            constexpr std::string_view spent_food = "SpentOnFood";
            constexpr std::string_view spent_entry = "SpentOnParkEntry";
            constexpr std::string_view spent_rides = "SpentOnRides";
            constexpr std::string_view spent_souvenirs = "SpentOnSouvenirs";
            constexpr std::string_view total_spent = "TotalSpent";
            constexpr std::string_view withdrawn = "WithdrawnCash";
            constexpr std::string_view consumption = "Consumption";
            constexpr std::string_view food_f = "FoodF";
            constexpr std::string_view drink_f = "DrinkF";
            constexpr std::string_view toilet_f = "ToiletF";
            constexpr std::string_view current_health = "CurrentHealth";
            constexpr std::string_view target_health = "TargetHealth";
            constexpr std::string_view energy_f = "EnergyF";
            constexpr std::string_view happiness_f = "HappinessF";
            constexpr std::string_view nausea_f = "NauseaF";
            constexpr std::string_view sunburn_f = "SunBurnF";
            constexpr std::string_view favourite_ride = "FavouriteRide";
            constexpr std::string_view favourite_rating = "FavouriteRideRating";
            constexpr std::string_view intensity = "PreferedRideIntensity";
            constexpr std::string_view intensity_min = "PreferedIntensityMin";
            constexpr std::string_view intensity_max = "PreferedIntensityMax";
            constexpr std::string_view nausea_tolerance = "NauseaTolerance";
            constexpr std::string_view rides_done = "NumRidesDone";
            constexpr std::string_view drinks_bought = "NumDrinksBought";
            constexpr std::string_view food_bought = "NumFoodItemsBought";
            constexpr std::string_view souvenirs_bought = "NumSouvenirsBought";
            constexpr std::string_view photos_taken = "PhotosTaken";
            constexpr std::string_view time_in_park_int = "TimeInPark";
            constexpr std::string_view man_lost = "ManLost";
            constexpr std::string_view is_in_park = "IsInPark";
            constexpr std::string_view is_avatar = "IsAvatar";
            constexpr std::string_view is_facing_photo = "IsFacingPhoto";
            constexpr std::string_view guest_group = "GuestGroup";
            constexpr std::string_view assess_scenery = "AssessSceneryTimer";
            constexpr std::string_view bad_entertainer = "BadEntertainer";
            constexpr std::string_view consuming_amount = "ConsumingAmount";
            constexpr std::string_view enjoyed_last_ride = "EnjoyedLastRide";
            constexpr std::string_view last_ride_favourite = "LastRideWasFavourite";
            constexpr std::string_view got_gift = "GotGift";
            constexpr std::string_view stamps = "PassportStamps";
            constexpr std::string_view stamp_colour = "Colour";
            constexpr std::string_view stamp_post = "PassportPost";
            constexpr std::string_view stamp_x = "XPos";
            constexpr std::string_view stamp_y = "YPos";
            constexpr std::string_view gift = "Gift";
            constexpr std::string_view stamps_for_gift = "NumStampsRequiredForGift";
            constexpr std::string_view needs_cash = "NeedsCash";
            constexpr std::string_view want_leave = "WantLeavePark";
            constexpr std::string_view leaving_closed = "LeavingDueToClosedPark";
            constexpr std::string_view pool_need = "PoolNeed";
            constexpr std::string_view pool_preference = "PoolPreference";
            constexpr std::string_view time_in_pool = "TimeRemainingInPool";
            constexpr std::string_view price_modifier = "PriceModifier";
            constexpr std::string_view fireworks_seen = "FireworkCount";
            constexpr std::string_view lasers_seen = "LaserCount";
            constexpr std::string_view water_jets_seen = "WaterJetCount";
            constexpr std::string_view queueing_time = "QueueingTime";
            constexpr std::string_view wetness = "Wetness";
            constexpr std::string_view get_off_at = "StationToGetOffAt";
            constexpr std::string_view times_looped = "NumTimesLooped";
            constexpr std::string_view bad_food_time = "BadFoodTime";
            constexpr std::string_view swimsuit_body = "SwimsuitDefaultBody";
            constexpr std::string_view swimsuit_legs = "SwimsuitDefaultLegs";
            constexpr std::string_view swimsuit_design = "SwimsuitDefaultDesign";
            constexpr std::string_view seen_list = "SeenSpeciesList";
            constexpr std::string_view seen_objects = "ObjectsSeen";
            constexpr std::string_view seen_object = "Object";
            constexpr std::string_view seen_time = "Time";
            constexpr std::string_view seen_size = "ObjectsSeenSize";
            // player family
            constexpr std::string_view family_name = "AvatarName";
            constexpr std::string_view family_group = "GuestGroup";
            constexpr std::string_view family_version = "Version";
            // staff
            constexpr std::string_view staff_type_id = "StaffTypeId";
            constexpr std::string_view wage_level = "WageLevel";
            constexpr std::string_view warnings = "Warnings";
            constexpr std::string_view training = "Training";
            constexpr std::string_view think_timer = "ThinkTimer";
            constexpr std::string_view last_task_type = "LastTaskType";
            constexpr std::string_view thinks_last_task = "ThinksSinceLastTask";
            constexpr std::string_view thinks_different_task = "ThinksSinceDifferentTask";
            constexpr std::string_view thinks_no_task = "ThinksSinceNoTask";
            constexpr std::string_view thinks_happy = "ThinksSinceHappy";
            constexpr std::string_view laziness = "Laziness";
            constexpr std::string_view happiness = "Happiness";
            constexpr std::string_view grid_x = "GridSizeX";
            constexpr std::string_view grid_y = "GridSizeY";
            constexpr std::string_view start_col = "StartCol";
            constexpr std::string_view start_row = "StartRow";
            constexpr std::string_view start_state = "StartState";
            constexpr std::string_view patrol_runs = "PatrolZoneEncoded";
            constexpr std::string_view task_flags = "TaskFlags";
            constexpr std::string_view bins_emptied = "BinsEmptied";
            constexpr std::string_view gardens_watered = "GardensWatered";
            constexpr std::string_view grass_mown = "GrassMown";
            constexpr std::string_view paths_swept = "PathsSwept";
            constexpr std::string_view duty_waypoint = "DutyWayPoint";
            constexpr std::string_view mechanic_info = "ObjectMechanicInfo";
            constexpr std::string_view objects_fixed = "ObjectsFixed";
            constexpr std::string_view objects_inspected = "ObjectsInspected";
            constexpr std::string_view state_timer = "StateTimer";
            constexpr std::string_view mechanic_jobs = "Jobs";
            constexpr std::string_view job_attraction = "Attraction";
            constexpr std::string_view job_tasks = "Tasks";
            constexpr std::string_view anim_count = "AnimCount";
            constexpr std::string_view bad = "Bad";
            constexpr std::string_view facing = "Facing";
            constexpr std::string_view guests_ok = "NumGuestsOk";
            constexpr std::string_view show_piece = "ShowPieceIndex";
            constexpr std::string_view time_till_entertain = "TimeTillEntertain";
            constexpr std::string_view too_few_many = "TooFewManyGuestsTime";
            constexpr std::string_view attraction_instance = "AttractionInstance";
            constexpr std::string_view customer = "Customer";
            constexpr std::string_view scenery_item = "SceneryItem";
            constexpr std::string_view shop_item = "ShopItemInstance";
            constexpr std::string_view shelters_to_fill = "SheltersToFill";
            constexpr std::string_view enclosure_id = "EnclosureID";
            constexpr std::string_view dung_cleared = "DungCleared";
            constexpr std::string_view troughs_filled = "TroughsFilled";
            constexpr std::string_view keeper_holding = "Holding";
            constexpr std::string_view current_task = "CurrentTask";
            constexpr std::string_view task_gap = "TaskGapTime";
            constexpr std::string_view evaluations = "EvaluationHandler";
            constexpr std::string_view evaluated_attraction = "Attraction";
            constexpr std::string_view evaluated_flags = "EvaluatedRecentlyFlags";
            constexpr std::string_view life_guard_chair = "LifeGuardChair";
            constexpr std::string_view chair_been_set = "ChairBeenSet";
            // animals
            constexpr std::string_view palette = "Palette";
            constexpr std::string_view state_timer_a = "StateTimer";
            constexpr std::string_view time_in_park_f = "TimeInPark";
            constexpr std::string_view target_pos = "TargetPos";
            constexpr std::string_view leader = "Leader";
            constexpr std::string_view left_duck = "LeftDuck";
            constexpr std::string_view right_duck = "RightDuck";
            constexpr std::string_view left_fish = "LeftFish";
            constexpr std::string_view right_fish = "RightFish";
            constexpr std::string_view flight_route = "FlightRoute";
            constexpr std::string_view victim = "Victim";
            constexpr std::string_view litter_pecked = "LitterPecked";
            constexpr std::string_view guests_attacked = "GuestsAttacked";
            constexpr std::string_view fish_type = "FishType";
            constexpr std::string_view swim_radius = "SwimRadius";
            constexpr std::string_view swim_speed_step = "SwimSpeedPerStep";
            constexpr std::string_view swim_turn_step = "SwimTurnSpeedPerStep";
            constexpr std::string_view normal_swim_speed = "NormalSwimSpeed";
            // zoo animal
            constexpr std::string_view wa_name = "Name";
            constexpr std::string_view wa_first_names = "FirstAndMiddleName";
            constexpr std::string_view wa_suffix = "GenerationSuffix";
            constexpr std::string_view wa_is_male = "IsMale";
            constexpr std::string_view wa_is_adult = "IsAdult";
            constexpr std::string_view wa_birth = "DateOfBirth";
            constexpr std::string_view wa_health = "Health";
            constexpr std::string_view wa_food = "Food";
            constexpr std::string_view wa_drink = "Drink";
            constexpr std::string_view wa_tiredness = "Tiredness";
            constexpr std::string_view wa_social = "Social";
            constexpr std::string_view wa_dung = "Dung";
            constexpr std::string_view wa_sleeping = "IsSleeping";
            constexpr std::string_view wa_tranquilised = "IsTranquilised";
            constexpr std::string_view wa_pickup = "CanBePickedUp";
            constexpr std::string_view wa_crate = "InCrate";
            constexpr std::string_view wa_paid = "BeenPaidFor";
            constexpr std::string_view wa_fee = "AdoptionFee";
            constexpr std::string_view wa_adopters = "AdoptionList";
            constexpr std::string_view adopter_guest = "GuestPtr";
            constexpr std::string_view adopter_name = "PeepName";
            constexpr std::string_view adopter_fee = "InitialFee";
            constexpr std::string_view wa_hunger = "SSHunger";
            constexpr std::string_view wa_life = "SSLifeExpectancy";
            constexpr std::string_view wa_enjoyment = "SSPeepEnjoyment";
            constexpr std::string_view wa_species_social = "SSSocial";
            constexpr std::string_view wa_water = "SSWaterReq";
            constexpr std::string_view wa_type = "Type";
            constexpr std::string_view wa_entry = "Entry";
            constexpr std::string_view wa_family = "FamilyMembership";
            constexpr std::string_view wa_visual = "Visual";
            constexpr std::string_view wa_pregnancy = "PregnancyTimer";
            constexpr std::string_view wa_babies = "NumBabiesInWomb";
            constexpr std::string_view wa_rest = "DontBreedTimer";
            constexpr std::string_view wa_flags = "Flags";
            constexpr std::string_view wa_father_member = "FatherFamilyMember";
            // its family member
            constexpr std::string_view fm_member = "Member";
            constexpr std::string_view fm_mother = "Mother";
            constexpr std::string_view fm_father = "Father";
            constexpr std::string_view wa_enclosure_score = "EnclosureHealthScore";
            constexpr std::string_view wa_thoughts = "ThoughtsAbout";
            constexpr std::string_view wa_low_health = "LowHealthTimer";
            constexpr std::string_view wa_colon = "ColonFullness";
            constexpr std::string_view wa_greed = "Greed";
            constexpr std::string_view wa_troughs_empty = "FoodTroughsEmptyCounter";
            constexpr std::string_view wa_troughs_taken = "AllFoodTroughsOccupiedCounter";
            constexpr std::string_view wa_house_unreached = "FailedToReachShelterCounter";
            constexpr std::string_view wa_birth_away = "FailedToGiveBirthAtShelterCounter";
            // groups
            constexpr std::string_view g_type = "GuestGroupType";
            constexpr std::string_view g_num_members = "NumMembers";
            constexpr std::string_view g_leader = "Leader";
            constexpr std::string_view g_members = "Members";
            constexpr std::string_view g_avatar = "Avatar";
            constexpr std::string_view g_flock_state = "FlockState";
            constexpr std::string_view g_flock_sub = "FlockSubState";
            constexpr std::string_view g_flock_focus = "FlockFocus";
            constexpr std::string_view g_flock_target = "FlockTarget";
            constexpr std::string_view g_flock_index = "FlockIndex";
            constexpr std::string_view g_flock_progress = "FlockProgress";
            constexpr std::string_view g_flock_decay = "FlockDecay";
            constexpr std::string_view g_avg_energy = "AvgEnergy";
            constexpr std::string_view g_avg_happiness = "AvgHappiness";
            constexpr std::string_view g_avg_nausea = "AvgNausea";
            constexpr std::string_view g_avg_sunburn = "AvgSunBurn";
            constexpr std::string_view g_min_food = "MinFood";
            constexpr std::string_view g_min_drink = "MinDrink";
            constexpr std::string_view g_max_toilet = "MaxToilet";
            constexpr std::string_view g_min_intensity = "MinIntensity";
            constexpr std::string_view g_max_intensity = "MaxIntensity";
            constexpr std::string_view g_sp_type = "SetPieceType";
            constexpr std::string_view g_sp_state = "SetPieceState";
            constexpr std::string_view g_sp_focus = "SetPieceFocus";
            constexpr std::string_view g_sp_path = "SetPiecePath";
            constexpr std::string_view g_sp_actor0 = "SetPieceActor0";
            constexpr std::string_view g_sp_actor1 = "SetPieceActor1";
            constexpr std::string_view g_sp_pos = "SetPiecePos";
            constexpr std::string_view g_sp_photo = "SetPieceTakePhoto";
            constexpr std::string_view g_hold_hands = "HoldHandsRouteController";
            constexpr std::string_view g_sp_pause = "SetPiecePause";
            constexpr std::string_view g_sp_photo_f = "SetPiecePhotoF";
            constexpr std::string_view g_sp_vista = "SetPieceVistaPoint";
            constexpr std::string_view g_aligned = "NumMembersAlignedForPhoto";
            constexpr std::string_view g_in_pool = "InPoolTarget";
            constexpr std::string_view g_next_chooser = "NextChooser";
            constexpr std::string_view g_desired = "DesiredObjects";
            constexpr std::string_view g_next_anim = "NextActorAnim";
            constexpr std::string_view g_first_decision = "FirstDecision";
            // hand hold routes
            constexpr std::string_view hh_left = "PeepLeft";
            constexpr std::string_view hh_middle = "PeepMiddle";
            constexpr std::string_view hh_right = "PeepRight";
            constexpr std::string_view hh_position = "Position";
            constexpr std::string_view hh_angle = "Angle";
            constexpr std::string_view hh_radius = "Radius";
            constexpr std::string_view hh_size = "Size";
            constexpr std::string_view hh_offset_left = "OffsetLeft";
            constexpr std::string_view hh_offset_right = "OffsetRight";
            constexpr std::string_view hh_speed = "Speed";
            constexpr std::string_view hh_speed_left = "SpeedLeft";
            constexpr std::string_view hh_speed_middle = "SpeedMiddle";
            constexpr std::string_view hh_speed_right = "SpeedRight";
            constexpr std::string_view hh_anim_left = "AnimLeft";
            constexpr std::string_view hh_anim_middle = "AnimMiddle";
            constexpr std::string_view hh_anim_right = "AnimRight";
            constexpr std::string_view hh_way = "WayPoints";
            constexpr std::string_view hh_way_words[3] = { "word1", "word2", "word3" };
            constexpr std::string_view hh_way_points = "points";
            // holders
            constexpr std::string_view h_owner = "Person";
            constexpr std::string_view h_consuming = "ConsumingItem";
            constexpr std::string_view h_head = "HeadHolder";
            constexpr std::string_view h_lhand = "LHandHolder";
            constexpr std::string_view h_rhand = "RHandHolder";
            constexpr std::string_view h_lpocket = "LPocketHolder";
            constexpr std::string_view h_rpocket = "RPocketHolder";
            constexpr std::string_view h_umbrella = "Umbrella";
            constexpr std::string_view h_sunglasses = "Sunglasses";
            constexpr std::string_view h_swimsuit = "Swimsuit";
            constexpr std::string_view h_slotless = "SlotlessHolders";
            constexpr std::string_view h_hidden = "HiddenBits";
            // items
            constexpr std::string_view i_definition = "CIDEntry";
            constexpr std::string_view i_name = "Name";
            constexpr std::string_view i_food = "Food";
            constexpr std::string_view i_drink = "Drink";
            constexpr std::string_view i_nausea = "Nausea";
            constexpr std::string_view i_bad = "Bad";
            constexpr std::string_view i_becomes = "Becomes";
            constexpr std::string_view i_voucher = "VoucherTarget";
            constexpr std::string_view i_colour0 = "FlexiColour0";
            constexpr std::string_view i_colour1 = "FlexiColour1";
            constexpr std::string_view i_colour2 = "FlexiColour2";
            constexpr std::string_view i_inventory = "InventoryChoice";
            constexpr std::string_view i_price = "Price";
            constexpr std::string_view i_total_sold = "TotalSold";
            constexpr std::string_view i_extras = "Extras";
            constexpr std::string_view i_sale_item = "SaleItem";
            constexpr std::string_view i_stall = "Stall";
            constexpr std::string_view i_setting = "Setting";
            // litter
            constexpr std::string_view l_position = "Position";
            constexpr std::string_view l_orientation = "Orientation";
            constexpr std::string_view l_type = "LitterType";
            constexpr std::string_view l_state = "LitterState";
            constexpr std::string_view l_create = "CreateTime";
            constexpr std::string_view l_tile = "PathTile";
            constexpr std::string_view l_flags = "Flags";
            // animal house
            constexpr std::string_view house_placed = "Shelter";
            constexpr std::string_view feeding = "FeedingInterval";
            constexpr std::string_view since_fed = "TimeSinceFeeding";
            constexpr std::string_view food_trough = "FoodTrough";
            constexpr std::string_view trough_foods = "Foods";
            constexpr std::string_view food_left = "Eats";
            constexpr std::string_view food_whole = "EatsTotal";
            // part group
            constexpr std::string_view pg_symbol = "SymbolName";
            constexpr std::string_view entry_symbol = "SYMBOLNAME";
            constexpr std::string_view pg_section = "PartGroup";
            constexpr std::string_view pg_sex = "PeopleSex";
            constexpr std::string_view pg_type = "PeopleType";
        } // namespace at

        // ---- tolerant scalar readers over possibly-null attribute values ----

        constexpr u32 kFillBits = 0xCDCDCDCDu;
        constexpr usize kMaxVisited = 4096; // upper bound on list lengths kept in the model

        std::optional<const Value&> sub(std::optional<const Value&> v, std::string_view n) noexcept
        {
            return v ? v->field(n) : std::nullopt;
        }

        /// The 32 bits of a numeric slot, whichever way it was declared.
        std::optional<u32> bits32(std::optional<const Value&> v) noexcept
        {
            if (!v)
                return std::nullopt;
            switch (v->kind())
            {
                case ValueKind::Float:
                    return std::bit_cast<u32>(v->as_float());
                case ValueKind::Integer:
                    return static_cast<u32>(v->as_integer());
                case ValueKind::Bool:
                    return v->as_bool() ? 1u : 0u;
                default:
                    return std::nullopt;
            }
        }

        std::optional<f32> opt_f32(std::optional<const Value&> v) noexcept
        {
            const auto b = bits32(v);
            if (!b || *b == kFillBits)
                return std::nullopt;
            const auto f = std::bit_cast<f32>(*b);
            if (!std::isfinite(f))
                return std::nullopt;
            return f;
        }
        f32 read_f32(std::optional<const Value&> v, f32 def = 0) noexcept
        {
            return opt_f32(v).value_or(def);
        }

        std::optional<i32> opt_i32(std::optional<const Value&> v) noexcept
        {
            const auto b = bits32(v);
            if (!b || *b == kFillBits)
                return std::nullopt;
            return static_cast<i32>(*b);
        }
        i32 read_i32(std::optional<const Value&> v, i32 def = 0) noexcept
        {
            return opt_i32(v).value_or(def);
        }

        u8 read_u8(std::optional<const Value&> v, u8 def = 0) noexcept
        {
            const auto b = bits32(v);
            if (!b || *b == kFillBits)
                return def;
            return static_cast<u8>(*b);
        }

        bool flag(std::optional<const Value&> v, bool def = false) noexcept
        {
            const auto b = bits32(v);
            if (!b || *b == kFillBits)
                return def;
            return *b != 0;
        }

        std::string str(std::optional<const Value&> v)
        {
            if (v && v->kind() == ValueKind::String)
                return std::string(v->text());
            return { };
        }

        PeopleRef ref(std::optional<const Value&> v, const ObjectIndex* index) noexcept
        {
            if (!v)
                return { };
            u64 id = 0;
            if (v->kind() == ValueKind::Reference)
                id = v->as_reference();
            else if (v->kind() == ValueKind::Integer && v->as_integer() > 0)
                id = static_cast<u64>(v->as_integer());
            if (id == 0 || !index->find(id))
                return { };
            return { id };
        }

        f32 vec_component(f32 f) noexcept
        {
            if (!std::isfinite(f) || std::bit_cast<u32>(f) == kFillBits)
                return 0;
            return f;
        }

        PeopleVec3 vec3(std::optional<const Value&> v) noexcept
        {
            if (!v)
                return { };
            const auto f = v->floats();
            if (f.size() < 3)
                return { };
            return { vec_component(f[0]), vec_component(f[1]), vec_component(f[2]) };
        }

        /// Translation row of a world matrix.
        PeopleVec3 matrix_position(std::optional<const Value&> v) noexcept
        {
            if (!v)
                return { };
            const auto f = v->floats();
            if (f.size() != 16)
                return { };
            return { vec_component(f[12]), vec_component(f[13]), vec_component(f[14]) };
        }

        std::vector<PeopleRef> ref_list(std::optional<const Value&> v, const ObjectIndex* index, usize cap)
        {
            std::vector<PeopleRef> out;
            if (!v || v->kind() != ValueKind::List)
                return out;
            const auto items = v->items();
            out.reserve(std::min(items.size(), cap));
            for (usize i = 0; i < items.size() && i < cap; ++i)
                out.push_back(ref(items[i], index));
            return out;
        }

        std::array<Thought, kThoughtSlots> thoughts(std::optional<const Value&> v, const ObjectIndex* index)
        {
            std::array<Thought, kThoughtSlots> out;
            if (!v || v->kind() != ValueKind::List)
                return out;
            const auto items = v->items();
            for (usize i = 0; i < items.size() && i < kThoughtSlots; ++i)
            {
                std::optional<const Value&> t = items[i];
                out[i].about = ref(sub(t, at::thought_about), index);
                out[i].other = ref(sub(t, at::thought_person), index);
                out[i].id = read_i32(sub(t, at::thought_id));
                out[i].time = core::none_if_negative(read_f32(sub(t, at::thought_time), -1));
                out[i].variant = read_i32(sub(t, at::thought_variant));
            }
            return out;
        }

        std::vector<PassportStamp> stamps(std::optional<const Value&> v, const ObjectIndex* index)
        {
            std::vector<PassportStamp> out;
            if (!v || v->kind() != ValueKind::List)
                return out;
            for (std::optional<const Value&> s : v->items())
                out.push_back({ .colour = read_i32(sub(s, at::stamp_colour)), .post = ref(sub(s, at::stamp_post), index), .x = read_f32(sub(s, at::stamp_x)), .y = read_f32(sub(s, at::stamp_y)) });
            return out;
        }

        Mood mood(std::optional<const Value&> v) noexcept
        {
            return Mood {
                .energy = read_f32(sub(v, at::energy_f), 0.5f),
                .happiness = read_f32(sub(v, at::happiness_f), 0.5f),
                .nausea = read_f32(sub(v, at::nausea_f), 0),
                .sunburn = opt_f32(sub(v, at::sunburn_f)),
            };
        }

        Person build_person(const DecodedObject* o, const ObjectIndex* index, PersonType default_type)
        {
            const auto get = [&](std::string_view n) { return o->find(n); };
            const auto mask = [&](std::string_view n) { return bits32(get(n)).value_or(0); };
            Person p {
                .id = o->id,
                .type = static_cast<PersonType>(read_u8(get(at::person_type), static_cast<u8>(default_type))),
                .sub_type = read_u8(get(at::sub_type)),
                .name = str(get(at::name)),
                .position = matrix_position(get(at::world_matrix)),
                .heading = { read_f32(get(at::facing_angle)) },
                .lane_offset = vec3(get(at::path_offset)),
                .state = static_cast<PersonState>(read_i32(get(at::state))),
                .sub_state = read_i32(get(at::sub_state)),
                .state_target = ref(get(at::state_target), index),
                .decide_time = read_f32(get(at::decide_time)),
                .start_time = read_f32(get(at::start_date)),
                .animation = {
                    .anim_type = core::none_if_negative(read_i32(get(at::anim_type), -1)),
                    .walk = core::none_if_negative(read_i32(get(at::current_walk_anim), -1)),
                    .idle = core::none_if_negative(read_i32(get(at::idle_anim), -1)),
                    .alternate_walk = core::none_if_negative(read_i32(get(at::alternate_walk_anim), -1)),
                    .playback_time = read_f32(get(at::anim_time)),
                    .playback_rate = read_f32(get(at::anim_speed)),
                    .walk_speed = read_f32(get(at::move_speed)),
                },
                .appearance = {
                    .head = ref(get(at::head_group), index),
                    .body = ref(get(at::body_group), index),
                    .legs = ref(get(at::legs_group), index),
                    .swim_body = ref(get(at::swim_body_group), index),
                    .swim_legs = ref(get(at::swim_legs_group), index),
                    .palettes = { read_u8(get(at::skin_palette), 255), read_u8(get(at::upper_palette), 255), read_u8(get(at::lower_palette), 255), read_u8(get(at::upper_swim_palette), 255), read_u8(get(at::lower_swim_palette), 255) },
                    .optionals = { mask(at::head_optionals), mask(at::body_optionals), mask(at::legs_optionals) },
                    .wearing_swimsuit = flag(get(at::use_swim_suit)),
                    .level_of_detail = read_u8(get(at::level_of_detail)),
                    .visible = flag(get(at::rendering), true),
                },
                .look_at = {
                    .type = read_i32(get(at::look_type)),
                    .target = ref(get(at::look_target), index),
                    .horizontal = { read_f32(get(at::look_h)) },
                    .vertical = { read_f32(get(at::look_v)) },
                    .distance = { read_f32(get(at::look_dist), 1.5f) },
                    .extra_bits = bits32(get(at::look_extra)).value_or(0),
                },
                .thoughts = thoughts(get(at::recent_thoughts), index),
                .attractions_visited = ref_list(get(at::attractions_visited), index, kMaxVisited),
                .attraction_info = ref(get(at::attraction_info), index),
                .route_controller = ref(get(at::route_controller), index),
                .holder = ref(get(at::holders), index),
                .time_to_next_think = units::Seconds { read_f32(get(at::time_to_next_think)) },
                .thinks_to_big_think = read_i32(get(at::thinks_to_big)),
                .thoughts_to_console = flag(get(at::thoughts_to_console)),
                .highlight = flag(get(at::highlight)),
                .on_ride_time = read_u8(get(at::on_ride_time)),
                .attraction_spot = core::none_if_negative(read_i32(get(at::attraction_entry_index), -1)),
                .raw_queueing_force_get_on = flag(get(at::queueing_force_get_on)),
                .raw_perform_interrupt = flag(get(at::perform_interrupt)),
            };
            // Unset is column and row -1 over no tiles.
            if (const AverageTile tile { .col = read_f32(get(at::avg_tile_col)), .row = read_f32(get(at::avg_tile_row)), .steps = read_f32(get(at::avg_tile_steps)) }; tile.steps > 0)
                p.average_tile = tile;
            if (const auto stops = get(at::transport_way_points); stops && stops->kind() == ValueKind::List)
                for (usize i = 0; i < stops->items().size() && i < kMaxVisited; ++i)
                {
                    std::optional<const Value&> stop = stops->items()[i];
                    p.transport_way_points.push_back({ .target = ref(sub(stop, at::way_point_target), index), .entry_index = read_i32(sub(stop, at::way_point_entry)), .exit_index = read_i32(sub(stop, at::way_point_exit)) });
                }
            if (std::optional<const Value&> world = get(at::world_matrix))
            {
                if (const auto f = world->floats(); f.size() == p.world.size())
                    std::ranges::copy(f, p.world.begin());
            }
            return p;
        }

        struct StaffClass
        {
            std::string_view name;
            StaffKind kind;
            PersonType type;
        };
        constexpr StaffClass kStaffClasses[] = {
            { cls::handyman, StaffKind::Handyman, PersonType::Handyman },     { cls::mechanic, StaffKind::Mechanic, PersonType::Mechanic },           { cls::security_guard, StaffKind::SecurityGuard, PersonType::SecurityGuard }, { cls::entertainer, StaffKind::Entertainer, PersonType::Entertainer }, { cls::vendor, StaffKind::Vendor, PersonType::Vendor }, { cls::animal_keeper, StaffKind::AnimalKeeper, PersonType::AnimalKeeper },
            { cls::life_guard, StaffKind::LifeGuard, PersonType::LifeGuard }, { cls::park_inspector, StaffKind::ParkInspector, PersonType::Special },
        };

        const StaffClass* staff_class(std::string_view name) noexcept
        {
            for (const auto& c : kStaffClasses)
                if (c.name == name)
                    return &c;
            return nullptr;
        }

        constexpr std::pair<std::string_view, AnimalKind> kAnimalClasses[] = { { cls::duck, AnimalKind::Duck }, { cls::seagull, AnimalKind::Seagull }, { cls::fish, AnimalKind::Fish } };

    } // namespace

    // ---- public small helpers ----

    std::optional<const Object&> resolve(PeopleRef r, const ObjectIndex* index) noexcept
    {
        if (r.id == 0)
            return std::nullopt;
        return index->find(r.id);
    }

    const char* to_string(PersonType v) noexcept
    {
        switch (v)
        {
            case PersonType::Child:
                return "child";
            case PersonType::Teen:
                return "teen";
            case PersonType::Adult:
                return "adult";
            case PersonType::Special:
                return "special";
            case PersonType::Handyman:
                return "handyman";
            case PersonType::Mechanic:
                return "mechanic";
            case PersonType::SecurityGuard:
                return "security-guard";
            case PersonType::Entertainer:
                return "entertainer";
            case PersonType::Vendor:
                return "vendor";
            case PersonType::AnimalKeeper:
                return "animal-keeper";
            case PersonType::LifeGuard:
                return "life-guard";
        }
        return "other";
    }

    const char* to_string(PersonState v) noexcept
    {
        switch (v)
        {
            case PersonState::Decision:
                return "decision";
            case PersonState::Dangling:
                return "dangling";
            case PersonState::FallToGround:
                return "fall-to-ground";
            case PersonState::Drowning:
                return "drowning";
            case PersonState::Wandering:
                return "wandering";
            case PersonState::SelectingPosition:
                return "selecting-position";
            case PersonState::Queueing:
                return "queueing";
            case PersonState::OnRide:
                return "on-ride";
            case PersonState::ExitingRide:
                return "exiting-ride";
            case PersonState::AtAttraction:
                return "at-attraction";
            case PersonState::HeadingFor:
                return "heading-for";
            case PersonState::Lost:
                return "lost";
            case PersonState::Rescued:
                return "rescued";
            case PersonState::Swimming:
                return "swimming";
            case PersonState::HighDive:
                return "high-dive";
            case PersonState::Jacuzzi:
                return "jacuzzi";
            case PersonState::Fleeing:
                return "fleeing";
            case PersonState::Passport:
                return "passport";
        }
        return "other";
    }

    const char* to_string(StaffKind v) noexcept
    {
        switch (v)
        {
            case StaffKind::Handyman:
                return "handyman";
            case StaffKind::Mechanic:
                return "mechanic";
            case StaffKind::SecurityGuard:
                return "security-guard";
            case StaffKind::Entertainer:
                return "entertainer";
            case StaffKind::Vendor:
                return "vendor";
            case StaffKind::AnimalKeeper:
                return "animal-keeper";
            case StaffKind::LifeGuard:
                return "life-guard";
            case StaffKind::ParkInspector:
                return "park-inspector";
        }
        return "other";
    }

    const char* to_string(PatrolError e) noexcept
    {
        switch (e)
        {
            case PatrolError::EmptyBox:
                return "runs for an empty box";
            case PatrolError::BadRun:
                return "a run of no tiles";
            case PatrolError::RunsShort:
                return "runs end before the box does";
            case PatrolError::RunsTooLong:
                return "runs go past the box";
        }
        return "bad patrol area";
    }

    std::expected<std::vector<PatrolTile>, PatrolError> patrol_tiles(const PatrolArea* area)
    {
        std::vector<PatrolTile> out;
        if (area->runs.empty())
            return out;
        // Cell (a, b) of the walk's grid, size_x wide; the diagonals (a + b constant) taken in turn, the even ones
        // with a rising, the odd ones falling.
        const i32 across = area->size_x;
        const i32 down = area->size_y;
        if (across == 0 || down == 0)
            return std::unexpected(PatrolError::EmptyBox);
        if (std::ranges::any_of(area->runs, [](i32 n) { return n <= 0; }))
            return std::unexpected(PatrolError::BadRun);
        usize run = 0;
        i32 left = area->runs[0];
        bool in = area->start_state;
        for (i32 d = 0; d <= across + down - 2; ++d)
        {
            const i32 low = std::max(0, d - (down - 1));
            const i32 high = std::min(d, across - 1);
            for (i32 i = 0; i <= high - low; ++i)
            {
                if (left == 0)
                {
                    if (++run == area->runs.size())
                        return std::unexpected(PatrolError::RunsShort);
                    left = area->runs[run];
                    in = !in;
                }
                const i32 a = d % 2 == 0 ? low + i : high - i;
                const i32 place = (d - a) * across + a;
                if (in)
                    out.push_back({ area->start_col + place % down, area->start_row + across - 1 - place / down });
                --left;
            }
        }
        if (left != 0 || run + 1 != area->runs.size())
            return std::unexpected(PatrolError::RunsTooLong);
        return out;
    }

    const char* to_string(AnimalKind v) noexcept
    {
        switch (v)
        {
            case AnimalKind::Duck:
                return "duck";
            case AnimalKind::Seagull:
                return "seagull";
            case AnimalKind::Fish:
                return "fish";
        }
        return "other";
    }

    const char* to_string(IssueKind k) noexcept
    {
        switch (k)
        {
            case IssueKind::PersonWithoutHolder:
                return "person-without-holder";
            case IssueKind::HolderOwnerNotPerson:
                return "holder-owner-not-person";
            case IssueKind::GuestWithoutGroup:
                return "guest-without-group";
            case IssueKind::GroupMemberNotGuest:
                return "group-member-not-guest";
            case IssueKind::GroupMemberCountMismatch:
                return "group-member-count-mismatch";
            case IssueKind::StatOutOfRange:
                return "stat-out-of-range";
            case IssueKind::SpendingBelowCategories:
                return "spending-below-categories";
        }
        return "unknown";
    }

    std::optional<GuestState> Person::guest_state() const noexcept
    {
        const auto v = static_cast<i32>(state);
        if (v < 12 || v > 20)
            return std::nullopt;
        return static_cast<GuestState>(v);
    }

    usize GuestGroup::live_members() const noexcept
    {
        return static_cast<usize>(std::count_if(members.begin(), members.end(), [](const PeopleRef& r) { return !r.is_none(); }));
    }

    // ---- builders ----

    std::optional<Guest> make_guest(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::guest)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        const auto cash = get(at::cash);
        const auto need = get(at::consumption);
        const Mood now = mood(get(at::current_health));
        return Guest {
            .person = build_person(o, index, PersonType::Adult),
            .cash = {
                .bank = read_i32(sub(cash, at::atm_cash)),
                .current = read_i32(sub(cash, at::current_cash)),
                .withdrawn = read_i32(sub(cash, at::withdrawn)),
                .spent_drink = read_i32(sub(cash, at::spent_drink)),
                .spent_food = read_i32(sub(cash, at::spent_food)),
                .spent_park_entry = read_i32(sub(cash, at::spent_entry)),
                .spent_rides = read_i32(sub(cash, at::spent_rides)),
                .spent_souvenirs = read_i32(sub(cash, at::spent_souvenirs)),
                .total_spent = read_i32(sub(cash, at::total_spent)),
            },
            .needs = {
                .food = read_f32(sub(need, at::food_f), 1),
                .drink = read_f32(sub(need, at::drink_f), 1),
                .toilet = read_f32(sub(need, at::toilet_f), 0),
            },
            .mood_now = now,
            .mood_target = get(at::target_health) ? mood(get(at::target_health)) : now,
            .ride_preference = {
                .intensity = static_cast<RideIntensity>(read_u8(get(at::intensity), 1)),
                .min = read_f32(get(at::intensity_min)),
                .max = read_f32(get(at::intensity_max)),
            },
            .nausea_tolerance = static_cast<NauseaTolerance>(read_u8(get(at::nausea_tolerance), 1)),
            .favourite_ride = ref(get(at::favourite_ride), index),
            .favourite_ride_rating = read_f32(get(at::favourite_rating)),
            .group = ref(get(at::guest_group), index),
            .counters = {
                .rides = read_i32(get(at::rides_done)),
                .drinks = read_i32(get(at::drinks_bought)),
                .food_items = read_i32(get(at::food_bought)),
                .souvenirs = read_i32(get(at::souvenirs_bought)),
                .photos = read_i32(get(at::photos_taken)),
                .times_lost = read_i32(get(at::man_lost)),
                .minutes_in_park = read_i32(get(at::time_in_park_int)),
            },
            .scenery_assess_timer = read_i32(get(at::assess_scenery)),
            .consuming_amount = read_f32(get(at::consuming_amount)),
            .in_park = flag(get(at::is_in_park), true),
            .is_avatar = flag(get(at::is_avatar)),
            .facing_photo = flag(get(at::is_facing_photo)),
            .bad_entertainer = flag(get(at::bad_entertainer)),
            .enjoyed_last_ride = flag(get(at::enjoyed_last_ride)),
            .last_ride_was_favourite = flag(get(at::last_ride_favourite)),
            .got_gift = flag(get(at::got_gift)),
            .passport_stamps = stamps(get(at::stamps), index),
            .needs_cash = flag(get(at::needs_cash)),
            .wants_leave_park = flag(get(at::want_leave)),
            .leaving_due_to_closed_park = flag(get(at::leaving_closed)),
            .pool_need = opt_f32(get(at::pool_need)),
            .pool_preference = opt_f32(get(at::pool_preference)),
            .time_in_pool = opt_f32(get(at::time_in_pool)).transform([](f32 s) { return units::Seconds { s }; }),
            .price_modifier = opt_f32(get(at::price_modifier)),
            .shots_seen = { read_i32(get(at::fireworks_seen)), read_i32(get(at::lasers_seen)), read_i32(get(at::water_jets_seen)) },
            // fmax and fmin drop a NaN for the bound.
            .queued = units::Seconds { std::fmax(read_f32(get(at::queueing_time)), 0.0f) },
            .wetness = std::fmin(std::fmax(read_f32(get(at::wetness)), 0.0f), 1.0f),
            .get_off_at = core::none_if_negative(read_i32(get(at::get_off_at), -1)).and_then([](i32 s) { return s <= 255 ? std::optional(static_cast<u8>(s)) : std::nullopt; }),
            .raw_times_looped = read_i32(get(at::times_looped)),
            .raw_bad_food_time = read_f32(get(at::bad_food_time)),
            .default_swimsuit = get(at::swimsuit_body) ? std::optional(DefaultSwimsuit { .body = str(get(at::swimsuit_body)), .legs = str(get(at::swimsuit_legs)), .raw_design = read_i32(get(at::swimsuit_design)) }) : std::nullopt,
        };
    }

    std::optional<Staff> make_staff(const DecodedObject* o, const ObjectIndex* index)
    {
        const auto* c = staff_class(o->class_name);
        if (!c)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        std::vector<i32> runs;
        if (const auto v = get(at::patrol_runs); v && v->kind() == ValueKind::List)
            // At most one more than a box of 255 x 255 tiles can need, so a longer list still reads as too long.
            for (usize i = 0; i < v->items().size() && i <= 255 * 255; ++i)
                runs.push_back(read_i32(v->items()[i]));
        Staff s {
            .person = build_person(o, index, c->type),
            .kind = c->kind,
            .type_id = read_i32(get(at::staff_type_id)),
            .wage_level = read_i32(get(at::wage_level), 1),
            .warnings = read_i32(get(at::warnings)),
            .training = read_i32(get(at::training)),
            .laziness = read_f32(get(at::laziness)),
            .happiness = read_f32(get(at::happiness), 0.5f),
            .think_timer = units::Seconds { read_f32(get(at::think_timer)) },
            .last_task_type = read_i32(get(at::last_task_type)),
            .thinks_since_last_task = core::none_if_negative(read_i32(get(at::thinks_last_task), -1)),
            .thinks_since_different_task = core::none_if_negative(read_i32(get(at::thinks_different_task), -1)),
            .thinks_since_no_task = core::none_if_negative(read_i32(get(at::thinks_no_task), -1)),
            .thinks_since_happy = core::none_if_negative(read_i32(get(at::thinks_happy), -1)),
            .patrol = { read_u8(get(at::start_col)), read_u8(get(at::start_row)), read_u8(get(at::grid_x)), read_u8(get(at::grid_y)), flag(get(at::start_state)), std::move(runs) },
            .task_flags = read_i32(get(at::task_flags)),
            .time_in_pool = opt_f32(get(at::time_in_pool)).transform([](f32 s) { return units::Seconds { s }; }),
        };
        switch (c->kind)
        {
            case StaffKind::Handyman:
            {
                s.work = HandymanWork {
                    .bins_emptied = read_i32(get(at::bins_emptied)),
                    .gardens_watered = read_i32(get(at::gardens_watered)),
                    .grass_mown = read_i32(get(at::grass_mown)),
                    .paths_swept = read_i32(get(at::paths_swept)),
                    .duty_waypoint = vec3(get(at::duty_waypoint)),
                };
                break;
            }
            case StaffKind::Mechanic:
            {
                s.work = MechanicWork {
                    .info = ref(get(at::mechanic_info), index),
                    .objects_fixed = read_i32(get(at::objects_fixed)),
                    .objects_inspected = read_i32(get(at::objects_inspected)),
                    .state_timer = read_f32(get(at::state_timer)),
                };
                if (const auto jobs = get(at::mechanic_jobs); jobs && jobs->kind() == ValueKind::List)
                    for (usize j = 0; j < jobs->items().size() && j < kMaxVisited; ++j)
                        std::get<MechanicWork>(s.work).jobs.push_back({ .attraction = ref(sub(jobs->items()[j], at::job_attraction), index), .tasks = read_i32(sub(jobs->items()[j], at::job_tasks)) });
                break;
            }
            case StaffKind::Entertainer:
            {
                s.work = EntertainerWork {
                    .anim_count = read_i32(get(at::anim_count)),
                    .bad = flag(get(at::bad)),
                    .facing = flag(get(at::facing)),
                    .guests_ok = flag(get(at::guests_ok)),
                    .show_piece_index = read_i32(get(at::show_piece)),
                    .time_till_entertain = read_f32(get(at::time_till_entertain)),
                    .too_few_many_guests_time = read_f32(get(at::too_few_many)),
                };
                break;
            }
            case StaffKind::Vendor:
            {
                s.work = VendorWork {
                    .attraction_instance = ref(get(at::attraction_instance), index),
                    .customer = ref(get(at::customer), index),
                    .scenery_item = ref(get(at::scenery_item), index),
                    .shop_item = ref(get(at::shop_item), index),
                };
                break;
            }
            case StaffKind::AnimalKeeper:
            {
                s.work = KeeperWork {
                    .shelters_to_fill = ref_list(get(at::shelters_to_fill), index, kMaxVisited),
                    .enclosure_id = read_i32(get(at::enclosure_id)),
                    .dung_cleared = read_i32(get(at::dung_cleared)),
                    .troughs_filled = read_i32(get(at::troughs_filled)),
                    .holding = static_cast<KeeperTool>(std::clamp<i32>(read_i32(get(at::keeper_holding)), 0, std::to_underlying(KeeperTool::Container))),
                };
                break;
            }
            case StaffKind::LifeGuard:
            {
                s.work = LifeGuardWork {
                    .chair = ref(get(at::life_guard_chair), index),
                    .chair_been_set = flag(get(at::chair_been_set)),
                };
                break;
            }
            case StaffKind::ParkInspector:
            {
                // One bit for each thing they report, in the order the game numbers its reports; the second is the
                // attraction itself looked at.
                constexpr i32 kLookedAt = 1 << 1;
                InspectorWork work { .task = read_i32(get(at::current_task)), .task_gap = units::Seconds { std::fmax(read_f32(get(at::task_gap)), 0.0f) }, .rides_done = read_i32(get(at::rides_done)), .queued = units::Seconds { std::fmax(read_f32(get(at::queueing_time)), 0.0f) } };
                if (const auto records = get(at::evaluations); records && records->kind() == ValueKind::List)
                    for (usize j = 0; j < records->items().size() && j < kMaxVisited; ++j)
                        if (const PeopleRef attraction = ref(sub(records->items()[j], at::evaluated_attraction), index); (read_i32(sub(records->items()[j], at::evaluated_flags)) & kLookedAt) != 0)
                            work.evaluated.push_back(attraction);
                s.work = std::move(work);
                break;
            }
            case StaffKind::SecurityGuard:
                break;
        }
        return s;
    }

    std::optional<Animal> make_animal(const DecodedObject* o, const ObjectIndex* index)
    {
        std::optional<AnimalKind> kind;
        for (const auto& [n, k] : kAnimalClasses)
            if (n == o->class_name)
                kind = k;
        if (!kind)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        Animal a {
            .id = o->id,
            .kind = *kind,
            .position = matrix_position(get(at::world_matrix)),
            .anim_type = read_i32(get(at::anim_type)),
            .anim_time = read_f32(get(at::anim_time)),
            .anim_speed = read_f32(get(at::anim_speed)),
            .state = read_i32(get(at::state)),
            .sub_state = read_i32(get(at::sub_state)),
            .state_timer = read_f32(get(at::state_timer_a)),
            .palette = read_u8(get(at::palette)),
            .time_in_park = read_f32(get(at::time_in_park_f)),
            .target = vec3(get(at::target_pos)),
            .leader = flag(get(at::leader)),
        };
        if (*kind == AnimalKind::Fish)
        {
            a.left = ref(get(at::left_fish), index);
            a.right = ref(get(at::right_fish), index);
            a.fish_type = read_i32(get(at::fish_type));
            a.swim_radius = read_f32(get(at::swim_radius));
            a.swim_speed_per_step = read_f32(get(at::swim_speed_step));
            a.swim_turn_speed_per_step = read_f32(get(at::swim_turn_step));
            a.normal_swim_speed = read_f32(get(at::normal_swim_speed));
        }
        else
        {
            a.left = ref(get(at::left_duck), index);
            a.right = ref(get(at::right_duck), index);
            a.flight_route = ref(get(at::flight_route), index);
        }
        if (*kind == AnimalKind::Seagull)
        {
            a.victim = ref(get(at::victim), index);
            a.litter_pecked = read_i32(get(at::litter_pecked));
            a.guests_attacked = read_i32(get(at::guests_attacked));
        }
        return a;
    }

    std::optional<ZooAnimal> make_zoo_animal(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::wild_animal)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        std::vector<ZooAdopter> adopters;
        if (const std::optional<const Value&> list = get(at::wa_adopters); list && list->kind() == ValueKind::List)
        {
            const auto items = list->items();
            for (usize i = 0; i < items.size() && i < kMaxAdopters; ++i)
            {
                std::optional<const Value&> a = items[i];
                adopters.push_back({ .guest = ref(sub(a, at::adopter_guest), index), .name = str(sub(a, at::adopter_name)), .fee = read_i32(sub(a, at::adopter_fee)) });
            }
        }
        return ZooAnimal {
            .id = o->id,
            .name_template = str(get(at::wa_name)),
            .first_names = str(get(at::wa_first_names)),
            .generation_suffix = read_i32(get(at::wa_suffix)),
            .is_male = flag(get(at::wa_is_male)),
            .is_adult = flag(get(at::wa_is_adult)),
            .date_of_birth = read_f32(get(at::wa_birth)),
            .health = read_f32(get(at::wa_health)),
            .food = read_f32(get(at::wa_food)),
            .drink = read_f32(get(at::wa_drink)),
            .tiredness = read_f32(get(at::wa_tiredness)),
            .social = read_f32(get(at::wa_social)),
            .dung = read_f32(get(at::wa_dung)),
            .sleeping = flag(get(at::wa_sleeping)),
            .tranquilised = flag(get(at::wa_tranquilised)),
            .can_be_picked_up = flag(get(at::wa_pickup)),
            .in_crate = flag(get(at::wa_crate)),
            .been_paid_for = flag(get(at::wa_paid)),
            .adoption_fee = read_i32(get(at::wa_fee)),
            .adopters = std::move(adopters),
            .species_hunger = read_i32(get(at::wa_hunger)),
            .species_life_expectancy = read_i32(get(at::wa_life)),
            .species_peep_enjoyment = read_i32(get(at::wa_enjoyment)),
            .species_social = read_i32(get(at::wa_species_social)),
            .species_water_req = read_i32(get(at::wa_water)),
            .type = read_i32(get(at::wa_type)),
            .entry = ref(get(at::wa_entry), index),
            .family_membership = ref(get(at::wa_family), index),
            .visual = ref(get(at::wa_visual), index),
            .pregnancy_timer = core::none_if_negative(read_f32(get(at::wa_pregnancy), -1)),
            .babies_in_womb = read_i32(get(at::wa_babies)),
            .dont_breed_timer = read_f32(get(at::wa_rest)),
            .flags = static_cast<u32>(read_i32(get(at::wa_flags))),
            .mate = ref(get(at::wa_father_member), index),
            .enclosure_health_score = read_f32(get(at::wa_enclosure_score)),
            .low_health_time = read_f32(get(at::wa_low_health)),
            .colon_fullness = read_f32(get(at::wa_colon)),
            .troughs_found_empty = read_i32(get(at::wa_troughs_empty)),
            .troughs_found_taken = read_i32(get(at::wa_troughs_taken)),
            .house_out_of_reach = read_i32(get(at::wa_house_unreached)),
            .births_away_from_house = read_i32(get(at::wa_birth_away)),
            .greed = read_f32(get(at::wa_greed), 0.5f),
            .thoughts = thoughts(get(at::wa_thoughts), index),
        };
    }

    std::optional<GuestGroup> make_guest_group(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::group)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        GuestGroup g {
            .id = o->id,
            .group_type = read_i32(get(at::g_type)),
            .num_members = read_i32(get(at::g_num_members)),
            .leader = ref(get(at::g_leader), index),
            .avatar = ref(get(at::g_avatar), index),
            .members = ref_list(get(at::g_members), index, kMaxGroupMembers),
            .flock_state = read_i32(get(at::g_flock_state)),
            .flock_sub_state = read_i32(get(at::g_flock_sub)),
            .flock_focus = ref(get(at::g_flock_focus), index),
            .flock_target = ref(get(at::g_flock_target), index),
            .flock_index = read_i32(get(at::g_flock_index)),
            .flock_progress = read_f32(get(at::g_flock_progress)),
            .flock_decay = read_f32(get(at::g_flock_decay)),
            .average_mood = {
                .energy = read_f32(get(at::g_avg_energy)),
                .happiness = read_f32(get(at::g_avg_happiness)),
                .nausea = read_f32(get(at::g_avg_nausea)),
                .sunburn = opt_f32(get(at::g_avg_sunburn)),
            },
            .min_food = read_f32(get(at::g_min_food)),
            .min_drink = read_f32(get(at::g_min_drink)),
            .max_toilet = read_f32(get(at::g_max_toilet)),
            .min_intensity = read_f32(get(at::g_min_intensity)),
            .max_intensity = read_f32(get(at::g_max_intensity)),
            .set_piece_type = read_i32(get(at::g_sp_type)),
            .set_piece_state = read_i32(get(at::g_sp_state)),
            .set_piece_focus = vec3(get(at::g_sp_focus)),
            .set_piece_path = ref(get(at::g_sp_path), index),
            .set_piece_actor0 = ref(get(at::g_sp_actor0), index),
            .set_piece_actor1 = ref(get(at::g_sp_actor1), index),
        };
        if (const auto pos = get(at::g_sp_pos); pos && pos->kind() == ValueKind::List)
        {
            const auto items = pos->items();
            for (usize i = 0; i < items.size() && i < kMaxGroupMembers; ++i)
                g.set_piece_positions.push_back(vec3(items[i]));
        }
        g.set_piece_take_photo = flag(get(at::g_sp_photo));
        g.hold_hands_route = ref(get(at::g_hold_hands), index);
        g.set_piece_pause = read_f32(get(at::g_sp_pause));
        g.set_piece_photo_f = vec3(get(at::g_sp_photo_f));
        g.set_piece_vista_point = ref(get(at::g_sp_vista), index);
        g.members_aligned_for_photo = core::none_if_negative(read_i32(get(at::g_aligned), -1));
        g.in_pool_target = ref(get(at::g_in_pool), index);
        g.raw_next_chooser = read_i32(get(at::g_next_chooser));
        g.raw_desired_objects = read_i32(get(at::g_desired));
        g.raw_next_actor_anim = read_i32(get(at::g_next_anim));
        g.raw_first_decision = flag(get(at::g_first_decision));
        return g;
    }

    std::optional<PlayerFamily> make_player_family(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::player_family)
            return std::nullopt;
        return PlayerFamily { .id = o->id, .name = str(o->find(at::family_name)), .group = ref(o->find(at::family_group), index), .raw_version = read_i32(o->find(at::family_version)) };
    }

    std::optional<HandHoldRoute> make_hand_hold_route(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::hand_hold_route)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        HandHoldRoute route {
            .id = o->id,
            .left = ref(get(at::hh_left), index),
            .middle = ref(get(at::hh_middle), index),
            .right = ref(get(at::hh_right), index),
            .position = vec3(get(at::hh_position)),
            .angle = { read_f32(get(at::hh_angle)) },
            .radius = read_f32(get(at::hh_radius)),
            .size = read_i32(get(at::hh_size)),
            .offset_left = read_f32(get(at::hh_offset_left)),
            .offset_right = read_f32(get(at::hh_offset_right)),
            .speed = read_f32(get(at::hh_speed)),
            .speeds = { read_f32(get(at::hh_speed_left)), read_f32(get(at::hh_speed_middle)), read_f32(get(at::hh_speed_right)) },
            .raw_anims = { read_i32(get(at::hh_anim_left)), read_i32(get(at::hh_anim_middle)), read_i32(get(at::hh_anim_right)) },
        };
        const auto way = get(at::hh_way);
        for (usize i = 0; i < route.raw_way_point_words.size(); ++i)
            route.raw_way_point_words[i] = static_cast<u16>(read_i32(sub(way, at::hh_way_words[i])));
        if (const auto points = sub(way, at::hh_way_points); points && points->kind() == ValueKind::List)
            for (usize i = 0; i < points->items().size() && i < kMaxVisited; ++i)
                route.way_points.push_back(vec3(points->items()[i]));
        return route;
    }

    std::optional<ItemHolder> make_item_holder(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::holder)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        ItemHolder h {
            .id = o->id,
            .owner = ref(get(at::h_owner), index),
            .consuming_slot = core::none_if_negative(read_i32(get(at::h_consuming), -1)),
            .head = ref(get(at::h_head), index),
            .left_hand = ref(get(at::h_lhand), index),
            .right_hand = ref(get(at::h_rhand), index),
            .left_pocket = ref(get(at::h_lpocket), index),
            .right_pocket = ref(get(at::h_rpocket), index),
            .umbrella = ref(get(at::h_umbrella), index),
            .sunglasses = ref(get(at::h_sunglasses), index),
            .swimsuit = ref(get(at::h_swimsuit), index),
            .slotless = ref_list(get(at::h_slotless), index, kMaxVisited),
        };
        if (const auto b = bits32(get(at::h_hidden)); b && *b != kFillBits)
            h.hidden_parts = *b;
        return h;
    }

    std::optional<CarriedItem> make_carried_item(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::carried)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        return CarriedItem {
            .id = o->id,
            .definition = ref(get(at::i_definition), index),
            .name = str(get(at::i_name)),
            .food = read_f32(get(at::i_food)),
            .drink = read_f32(get(at::i_drink)),
            .nausea = read_f32(get(at::i_nausea)),
            .bad = flag(get(at::i_bad)),
            .becomes = ref(get(at::i_becomes), index),
            .voucher_target = ref(get(at::i_voucher), index),
            .colours = { read_u8(get(at::i_colour0)), read_u8(get(at::i_colour1)), read_u8(get(at::i_colour2)) },
            .inventory_choice = core::none_if_negative(read_i32(get(at::i_inventory), -1)),
        };
    }

    std::optional<ShopItem> make_shop_item(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::shop_item)
            return std::nullopt;
        const auto get = [&](std::string_view n) { return o->find(n); };
        return ShopItem {
            .id = o->id,
            .definition = ref(get(at::i_definition), index),
            .name = str(get(at::i_name)),
            .price = read_i32(get(at::i_price)),
            .total_sold = read_i32(get(at::i_total_sold)),
            .extras = read_i32(get(at::i_extras)),
            .colours = { read_u8(get(at::i_colour0)), read_u8(get(at::i_colour1)), read_u8(get(at::i_colour2)) },
            .sale_item = ref(get(at::i_sale_item), index),
            .stall = ref(get(at::i_stall), index),
        };
    }

    std::optional<ShopExtra> make_shop_extra(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::shop_extra)
            return std::nullopt;
        return ShopExtra {
            .id = o->id,
            .definition = ref(o->find(at::i_definition), index),
            .setting = read_i32(o->find(at::i_setting)),
        };
    }

    std::optional<Litter> make_litter(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::litter)
            return std::nullopt;
        return Litter {
            .id = o->id,
            .position = vec3(o->find(at::l_position)),
            .orientation = vec3(o->find(at::l_orientation)),
            .type = read_u8(o->find(at::l_type)),
            .state = static_cast<LitterState>(read_u8(o->find(at::l_state))),
            .create_time = read_f32(o->find(at::l_create)),
            .path_tile = ref(o->find(at::l_tile), index),
            .flags = bits32(o->find(at::l_flags)),
        };
    }

    std::optional<AnimalHouseCare> make_animal_house_care(const DecodedObject* o, const ObjectIndex* index)
    {
        if (o->class_name != cls::animal_house)
            return std::nullopt;
        return AnimalHouseCare { .house = ref(o->find(at::house_placed), index), .feeding = read_u8(o->find(at::feeding), 1), .since_fed = std::max(0.0f, read_f32(o->find(at::since_fed))) };
    }

    std::optional<PartGroup> make_part_group(const DecodedObject* o)
    {
        if (o->class_name != cls::part_group)
            return std::nullopt;
        return PartGroup {
            .id = o->id,
            .symbol = str(o->find(at::pg_symbol)),
            .section = read_u8(o->find(at::pg_section)),
            .sex = read_u8(o->find(at::pg_sex)),
            .type = read_u8(o->find(at::pg_type)),
        };
    }

    // ---- loading ----

    std::expected<PeopleModel, Error> load_people(const SaveFile* file, const ObjectIndex* index)
    {
        PeopleModel m;
        // Decide once per class which builder applies, so unrelated objects are never decoded.
        enum class Slot : u8
        {
            None,
            Guest,
            Staff,
            Animal,
            Zoo,
            Group,
            HandHold,
            Family,
            Holder,
            Carried,
            ShopItem,
            ShopExtra,
            Litter,
            PartGroup,
            Passport,
            AnimalHouse,
        };
        std::vector<Slot> slot(file->classes.size(), Slot::None);
        for (usize i = 0; i < file->classes.size(); ++i)
        {
            const auto n = file->classes[i].name;
            if (n == cls::guest)
                slot[i] = Slot::Guest;
            else if (staff_class(n))
                slot[i] = Slot::Staff;
            else if (n == cls::duck || n == cls::seagull || n == cls::fish)
                slot[i] = Slot::Animal;
            else if (n == cls::wild_animal)
                slot[i] = Slot::Zoo;
            else if (n == cls::group)
                slot[i] = Slot::Group;
            else if (n == cls::hand_hold_route)
                slot[i] = Slot::HandHold;
            else if (n == cls::player_family)
                slot[i] = Slot::Family;
            else if (n == cls::holder)
                slot[i] = Slot::Holder;
            else if (n == cls::carried)
                slot[i] = Slot::Carried;
            else if (n == cls::shop_item)
                slot[i] = Slot::ShopItem;
            else if (n == cls::shop_extra)
                slot[i] = Slot::ShopExtra;
            else if (n == cls::litter)
                slot[i] = Slot::Litter;
            else if (n == cls::part_group)
                slot[i] = Slot::PartGroup;
            else if (n == cls::passport)
                slot[i] = Slot::Passport;
            else if (n == cls::animal_house)
                slot[i] = Slot::AnimalHouse;
        }
        for (const auto& obj : file->objects)
        {
            if (obj.class_index >= slot.size() || slot[obj.class_index] == Slot::None)
                continue;
            const auto decoded = decode_object(file, &obj);
            if (!decoded)
                return std::unexpected(decoded.error());
            const auto& d = *decoded;
            switch (slot[obj.class_index])
            {
                case Slot::Guest:
                    if (auto g = make_guest(&d, index))
                    {
                        // What they have seen is kept in an object of its own.
                        if (const auto list = resolve(ref(d.find(at::seen_list), index), index))
                            if (const auto seen = decode_object(file, &*list); seen && seen->class_name == cls::objects_seen)
                            {
                                g->raw_objects_seen_size = read_i32(seen->find(at::seen_size));
                                if (const auto items = seen->find(at::seen_objects); items && items->kind() == ValueKind::List)
                                    for (usize i = 0; i < items->items().size() && i < kMaxVisited; ++i)
                                        g->objects_seen.push_back({ .object = ref(sub(items->items()[i], at::seen_object), index), .time = read_f32(sub(items->items()[i], at::seen_time)) });
                            }
                        m.guests.push_back(std::move(*g));
                    }
                    break;
                case Slot::Family:
                    if (auto f = make_player_family(&d, index))
                        m.families.push_back(std::move(*f));
                    break;
                case Slot::Staff:
                    if (auto s = make_staff(&d, index))
                        m.staff.push_back(std::move(*s));
                    break;
                case Slot::Animal:
                    if (auto a = make_animal(&d, index))
                        m.animals.push_back(*a);
                    break;
                case Slot::Zoo:
                    if (auto z = make_zoo_animal(&d, index))
                    {
                        // Its species and its place are kept in objects of their own.
                        if (const auto entry = resolve(z->entry, index))
                            if (const auto e = decode_object(file, &*entry))
                                z->species = str(e->find(at::entry_symbol));
                        if (const auto visual = resolve(z->visual, index))
                            if (const auto v = decode_object(file, &*visual))
                                if (const auto world = v->find(at::world_matrix); world && world->floats().size() == z->world.size())
                                    std::ranges::copy(world->floats(), z->world.begin());
                        // Its family: the file names family member objects, each standing for one animal.
                        // shortcut: a member's Mother and Father are taken to name either members or animals, as no
                        // shipped park has a family to show which; settle it with a park saved with young.
                        const auto animal_of = [&](PeopleRef r) -> PeopleRef {
                            const auto o = resolve(r, index);
                            if (!o)
                                return { };
                            const auto d = decode_object(file, &*o);
                            if (!d)
                                return { };
                            if (d->class_name == cls::wild_animal)
                                return r;
                            return d->class_name == cls::family_member ? ref(d->find(at::fm_member), index) : PeopleRef { };
                        };
                        z->mate = animal_of(z->mate);
                        if (const auto member = resolve(z->family_membership, index))
                            if (const auto m = decode_object(file, &*member); m && m->class_name == cls::family_member)
                            {
                                z->mother = animal_of(ref(m->find(at::fm_mother), index));
                                z->father = animal_of(ref(m->find(at::fm_father), index));
                            }
                        m.zoo_animals.push_back(std::move(*z));
                    }
                    break;
                case Slot::Group:
                    if (auto g = make_guest_group(&d, index))
                        m.groups.push_back(std::move(*g));
                    break;
                case Slot::HandHold:
                    if (auto h = make_hand_hold_route(&d, index))
                        m.hand_hold_routes.push_back(std::move(*h));
                    break;
                case Slot::Holder:
                    if (auto h = make_item_holder(&d, index))
                        m.holders.push_back(std::move(*h));
                    break;
                case Slot::Carried:
                    if (auto c = make_carried_item(&d, index))
                    {
                        if (const auto entry = resolve(c->definition, index))
                            if (const auto e = decode_object(file, &*entry))
                                c->kind_symbol = str(e->find(at::pg_symbol));
                        m.carried_items.push_back(std::move(*c));
                    }
                    break;
                case Slot::ShopItem:
                    if (auto s = make_shop_item(&d, index))
                        m.shop_items.push_back(std::move(*s));
                    break;
                case Slot::ShopExtra:
                    if (auto s = make_shop_extra(&d, index))
                        m.shop_extras.push_back(*s);
                    break;
                case Slot::Litter:
                    if (auto l = make_litter(&d, index))
                        m.litter.push_back(*l);
                    break;
                case Slot::PartGroup:
                    if (auto g = make_part_group(&d))
                        m.part_groups.push_back(std::move(*g));
                    break;
                case Slot::Passport:
                    m.passport = PassportRules { .gift = ref(d.find(at::gift), index), .stamps_for_gift = read_i32(d.find(at::stamps_for_gift)) };
                    break;
                case Slot::AnimalHouse:
                    if (auto h = make_animal_house_care(&d, index))
                    {
                        // What is left in its food trough, from the food items the trough holds.
                        if (const auto trough = resolve(ref(d.find(at::food_trough), index), index))
                            if (const auto t = decode_object(file, &*trough); t && t->find(at::trough_foods) && t->find(at::trough_foods)->kind() == ValueKind::List)
                            {
                                f32 left = 0, whole = 0;
                                for (const Value& item : t->find(at::trough_foods)->items())
                                    if (const auto food = resolve(ref(item, index), index))
                                        if (const auto f = decode_object(file, &*food))
                                        {
                                            left += static_cast<f32>(std::max(0, read_i32(f->find(at::food_left))));
                                            whole += static_cast<f32>(std::max(0, read_i32(f->find(at::food_whole))));
                                        }
                                if (whole > 0)
                                    h->food = std::min(left / whole, 1.0f);
                            }
                        m.animal_houses.push_back(*h);
                    }
                    break;
                case Slot::None:
                    break;
            }
        }
        return m;
    }

    // ---- validation ----

    std::vector<Issue> validate(const PeopleModel* m)
    {
        std::vector<Issue> out;
        std::unordered_set<PeopleObjectId> guest_ids, person_ids, group_ids, owners;
        for (const auto& g : m->guests)
        {
            guest_ids.insert(g.person.id);
            person_ids.insert(g.person.id);
        }
        for (const auto& s : m->staff)
            person_ids.insert(s.person.id);
        for (const auto& g : m->groups)
            group_ids.insert(g.id);
        for (const auto& h : m->holders)
        {
            if (h.owner.is_none() || !person_ids.contains(h.owner.id))
                out.push_back({ IssueKind::HolderOwnerNotPerson, h.id });
            else
                owners.insert(h.owner.id);
        }
        const auto level = [&](f32 v, PeopleObjectId id) {
            if (!std::isfinite(v) || v < -0.001f || v > 1.001f)
                out.push_back({ IssueKind::StatOutOfRange, id });
        };
        for (const auto& g : m->guests)
        {
            const auto id = g.person.id;
            if (!owners.contains(id))
                out.push_back({ IssueKind::PersonWithoutHolder, id });
            if (g.group.is_none() || !group_ids.contains(g.group.id))
                out.push_back({ IssueKind::GuestWithoutGroup, id });
            level(g.needs.food, id);
            level(g.needs.drink, id);
            level(g.needs.toilet, id);
            for (const Mood* mood : { &g.mood_now, &g.mood_target })
            {
                level(mood->energy, id);
                level(mood->happiness, id);
                level(mood->nausea, id);
                if (mood->sunburn)
                    level(*mood->sunburn, id);
            }
            level(g.consuming_amount, id);
            const auto& c = g.cash;
            const i64 sum = i64 { c.spent_drink } + c.spent_food + c.spent_park_entry + c.spent_rides + c.spent_souvenirs;
            if (c.total_spent < sum)
                out.push_back({ IssueKind::SpendingBelowCategories, id });
        }
        for (const auto& s : m->staff)
        {
            if (!owners.contains(s.person.id))
                out.push_back({ IssueKind::PersonWithoutHolder, s.person.id });
            level(s.happiness, s.person.id);
            level(s.laziness, s.person.id);
        }
        for (const auto& g : m->groups)
        {
            for (const auto& member : g.members)
                if (!member.is_none() && !guest_ids.contains(member.id))
                    out.push_back({ IssueKind::GroupMemberNotGuest, g.id });
            if (g.num_members < 0 || static_cast<usize>(g.num_members) != g.live_members())
                out.push_back({ IssueKind::GroupMemberCountMismatch, g.id });
        }
        for (const auto& z : m->zoo_animals)
        {
            level(z.health, z.id);
            level(z.food, z.id);
            level(z.drink, z.id);
        }
        return out;
    }

} // namespace rct3::save::model
