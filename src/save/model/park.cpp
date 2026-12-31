// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/park.hpp"

#include "core/types.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <set>
#include <system_error>
#include <utility>

namespace rct3::save::model
{

    namespace
    {

        namespace fs = std::filesystem;

        // ---------------------------------------------------------------------------------------------------------
        // Format identifiers. Every class and attribute name the loader keys on lives here and nowhere else.
        // ---------------------------------------------------------------------------------------------------------
        namespace names
        {

            // Classes
            constexpr std::string_view kParkClass = "Park";
            constexpr std::string_view kMoneyClass = "Money";
            constexpr std::string_view kClockClass = "GameTime";
            constexpr std::string_view kAwardsClass = "Awards";
            constexpr std::string_view kGroupMixClass = "GuestDemographics";
            constexpr std::string_view kObjectiveClass = "Objective";
            constexpr std::string_view kChallengeClass = "Challenge";
            constexpr std::string_view kCampaignClass = "Campaign";
            constexpr std::string_view kResearchCategoryClass = "ResearchCategoryInstance";
            constexpr std::string_view kSimpleResearchClass = "SimpleResearch";
            constexpr std::string_view kMessageConsoleClass = "MessageConsole";
            constexpr std::string_view kDatabaseEntrySuffix = "DatabaseEntry";
            constexpr std::string_view kParticlePrefix = "Particle";
            constexpr std::string_view kSceneryEntryClass = "SIDDatabaseEntry";
            constexpr std::string_view kAttractionEntryClass = "AIDDatabaseEntry";
            constexpr std::string_view kAnimalSpeciesEntryClass = "WASDatabaseEntry";
            constexpr std::string_view kPathTypeEntryClass = "PathTypeDatabaseEntry";
            constexpr std::string_view kQueueTypeEntryClass = "QueueTypeDatabaseEntry";
            constexpr std::string_view kCarriedItemEntryClass = "CIDDatabaseEntry";
            // Condition classes are found by owning the slot attribute; these classes give the family.
            constexpr std::array kConditionKinds = {
                std::pair { std::string_view { "ParkValueCondition" }, ConditionKind::ParkValue },
                std::pair { std::string_view { "ParkGuestsCondition" }, ConditionKind::ParkGuests },
                std::pair { std::string_view { "ParkRatingCondition" }, ConditionKind::ParkRating },
                std::pair { std::string_view { "RideIncomeCondition" }, ConditionKind::RideIncome },
                std::pair { std::string_view { "ShopProfitCondition" }, ConditionKind::ShopProfit },
                std::pair { std::string_view { "RepayLoanCondition" }, ConditionKind::RepayLoan },
                std::pair { std::string_view { "CoasterCondition" }, ConditionKind::Coaster },
                std::pair { std::string_view { "ItemsBoughtCondition" }, ConditionKind::ItemsBought },
                std::pair { std::string_view { "VIPCondition" }, ConditionKind::Vip },
                std::pair { std::string_view { "PoolGuestsCondition" }, ConditionKind::PoolGuests },
                std::pair { std::string_view { "PoolIncomeCondition" }, ConditionKind::PoolIncome },
                std::pair { std::string_view { "NumAnimalsOfSpeciesCondition" }, ConditionKind::AnimalsOfSpecies },
                std::pair { std::string_view { "AnimalSalesProfitCondition" }, ConditionKind::AnimalSalesProfit },
                std::pair { std::string_view { "EnclosureVisitorsCondition" }, ConditionKind::GalleryVisitors },
                std::pair { std::string_view { "EnclosureIncomeCondition" }, ConditionKind::GalleryIncome },
                std::pair { std::string_view { "ReleaseAnimalsCondition" }, ConditionKind::AnimalsReleased },
                std::pair { std::string_view { "MinAnimalHealthCondition" }, ConditionKind::AnimalHealth },
                std::pair { std::string_view { "DungTargetCondition" }, ConditionKind::Dung },
                std::pair { std::string_view { "ViewingGalleriesCondition" }, ConditionKind::ViewingGalleries },
                std::pair { std::string_view { "NumWellThemedAttractionsCondition" }, ConditionKind::ThemedAttractions },
                std::pair { std::string_view { "NumSceneryItemsOfClassificationCondition" }, ConditionKind::SceneryItems },
                std::pair { std::string_view { "EscapedAnimalsCondition" }, ConditionKind::EscapedAnimals },
            };

            // Group mix attributes, in GroupMix::weights order
            constexpr std::array<std::string_view, 8> kGroupWeights { "Pop_LoneTeenager", "Pop_LoneAdult", "Pop_TeenageCouple", "Pop_AdultCouple", "Pop_TeenageGang", "Pop_AdultParty", "Pop_Family", "Pop_DayTrip" };
            constexpr std::string_view kSingleParent = "Prob_SingleParentFamily";

            // Park attributes
            constexpr std::string_view kName = "Name";
            constexpr std::string_view kScenarioName = "ScenarioName";
            constexpr std::string_view kScenarioDescription = "ScenarioDescription";
            constexpr std::string_view kObjectiveText = "ObjectiveText";
            constexpr std::string_view kBreakdownText = "ParkRatingBreakdownText";
            constexpr std::string_view kFlags = "Flags";
            constexpr std::string_view kOpening = "OpeningTimeMinutes";
            constexpr std::string_view kClosing = "ClosingTimeMinutes";
            constexpr std::string_view kGenerationRate = "GuestGenerationRate";
            constexpr std::string_view kIntensity = "GuestRideIntensityPreference";
            constexpr std::string_view kInitialHappiness = "InitialGuestHappiness";
            constexpr std::string_view kInitialHunger = "InitialGuestHunger";
            constexpr std::string_view kInitialThirst = "InitialGuestThirst";
            constexpr std::string_view kThinkCycle = "GuestThinkCycle";
            constexpr std::string_view kRatingPenalty = "ParkRatingPenalty";
            constexpr std::string_view kFenceEntry = "ParkFenceEntry";
            constexpr std::string_view kPools = "PeepsWantToUsePools";
            constexpr std::string_view kAdultAnimals = "AllowAdultAnimals";
            constexpr std::string_view kBabyAnimals = "AllowBabyAnimals";
            constexpr std::string_view kRescued = "RescuedAnimals";
            constexpr std::string_view kAnimalSpending = "OtherAnimalSpending";     ///< A ledger period's animal lines
            constexpr std::string_view kSpeciesSpending = "WildSpeciesExpenditure"; ///< The same, for each species
            constexpr std::string_view kAnimalBought = "CostBuying";
            constexpr std::string_view kAnimalSold = "Sales";
            constexpr std::string_view kAnimalFood = "Feeding";
            constexpr std::string_view kAnimalAdoptions = "Adoption";
            constexpr std::string_view kAnimalOther = "Other";
            constexpr std::string_view kSpeciesName = "SystemName";
            constexpr std::string_view kGuestsInPark = "GuestsInPark";
            constexpr std::string_view kAdultsInPark = "AdultsInPark";
            constexpr std::string_view kTeenagersInPark = "TeenagersInPark";
            constexpr std::string_view kChildrenInPark = "ChildrenInPark";
            constexpr std::string_view kGuestsOnWay = "GuestsOnWayToPark";
            constexpr std::string_view kIdealGuests = "IdealGuests";
            constexpr std::string_view kGuestIntake = "GuestIntake";
            constexpr std::string_view kAdultAppeal = "AdultAppeal";
            constexpr std::string_view kTeenagerAppeal = "TeenagerAppeal";
            constexpr std::string_view kChildrenAppeal = "ChildrenAppeal";
            constexpr std::string_view kAssessedFee = "AssessedEntranceFee";
            constexpr std::string_view kParkRating = "ParkRating";
            constexpr std::string_view kPublicity = "PublicityLevel";

            // Money attributes
            constexpr std::string_view kCash = "Cash";
            constexpr std::string_view kLoan = "Loan";
            constexpr std::string_view kMaxLoan = "MaxLoan";
            constexpr std::string_view kEntranceFee = "EntranceFee";
            constexpr std::string_view kInterest = "InterestRate";
            constexpr std::string_view kLandBuy = "LandBuyCost";
            constexpr std::string_view kLandSell = "LandSellCost";
            constexpr std::string_view kRightsBuy = "BuildRitesBuyCost";
            constexpr std::string_view kRightsSell = "BuildRitesSellCost";
            constexpr std::string_view kGuestCash = "AverageGuestCash";
            constexpr std::string_view kGuestBank = "AverageGuestATMFunds";
            constexpr std::string_view kCashLessLoan = "CashLessLoan";
            constexpr std::string_view kCompanyValue = "CompanyValue";
            constexpr std::string_view kExpenditure = "Expendature";
            constexpr std::string_view kIncome = "Income";
            constexpr std::string_view kParkValue = "ParkValue";
            constexpr std::string_view kSharePrice = "SharePrice";
            constexpr std::string_view kWeeklyProfit = "WeeklyProfit";
            constexpr std::string_view kLedger = "MonthlyExpendature";
            constexpr std::string_view kCumulative = "CumulativeExpendature";

            // Clock attributes
            constexpr std::string_view kTime = "Time";
            constexpr std::string_view kZeroTime = "ZeroTime";
            constexpr std::string_view kDayNight = "DayNightTime";
            constexpr std::string_view kDayNightMode = "DayNightMode";
            constexpr std::string_view kDayNightRendered = "DayNightTimeAsRendered";

            // Awards attributes
            constexpr std::string_view kAwardsArray = "AwardsArray";
            constexpr std::string_view kAwardTypes = "AwardTypes";
            constexpr std::string_view kAwardType = "AwardType";
            constexpr std::string_view kAwardsAvailable = "AwardsAvailable";
            constexpr std::string_view kMonthsBeforeAwards = "MonthsBeforeAwardsStart";
            constexpr std::string_view kSettingArray = "SettingArray";
            constexpr std::string_view kPrizeMoney = "PrizeMoney";
            constexpr std::string_view kDangerousCoaster = "NumDangerousCoasterEvents";
            constexpr std::string_view kDangerousPool = "NumDangerousPoolEvents";

            // Objective attributes
            constexpr std::string_view kDifficulty = "Difficulty";
            constexpr std::string_view kObjectiveId = "ObjectiveId";
            constexpr std::string_view kPrize = "Prize";
            constexpr std::string_view kSuccess = "Success";
            constexpr std::string_view kConditionId = "ConditionId";
            constexpr std::string_view kCompleted = "Completed";
            constexpr std::string_view kConsistant = "Consistant";
            constexpr std::string_view kConsistantFlags = "ConsistantFlags";
            constexpr std::string_view kStartTime = "StartTime";
            constexpr std::string_view kNextCheckTime = "NextCheckTime";
            constexpr std::string_view kValue = "Value";
            constexpr std::string_view kGreaterThan = "GT";
            constexpr std::string_view kCompareValue = "CmpVal";
            constexpr std::string_view kConditionFlags = "Flags";
            constexpr std::string_view kRidesRequired = "NumRequired";
            constexpr std::string_view kVipWishes = "SubConditionFlags";
            constexpr std::string_view kVipWho = "SubTypeVIP";
            constexpr std::string_view kVipFirst = "FirstInsertTime";
            constexpr std::string_view kVipNext = "NextInsertVIPTime";
            constexpr std::string_view kVipRetry = "InsertionInterval";
            constexpr std::string_view kVipStay = "MonthsToStayInPark";
            constexpr std::string_view kVipGuards = "NumBodyGuards";
            constexpr std::string_view kVipCoasters = "CoastersNeeded";
            constexpr std::string_view kVipExcitement = "MinExcitment";
            constexpr std::string_view kVipTheme = "PreferedStyle";
            constexpr std::string_view kVipScenery = "SceneryNeeded";
            constexpr std::string_view kVipLitter = "LitterTolerance";
            constexpr std::string_view kVipBreakdowns = "BreakdownTolerance";
            constexpr std::string_view kVipAutographs = "AutographTolerance";
            constexpr std::string_view kVipHappiness = "TargetHappiness";
            constexpr std::string_view kVipMet = "ConditionMet";
            constexpr std::string_view kVipWarnedMonth = "GivenMonthWarning";
            constexpr std::string_view kVipWarnedWeek = "GivenWeekWarning";
            constexpr std::string_view kVipStarted = "Started";
            constexpr std::string_view kVipEverVisited = "HasVIPEverVisited";
            constexpr std::string_view kVipSeenFireworks = "SeenFireworks";
            constexpr std::string_view kVipSeenScenery = "SeenScenery";
            constexpr std::string_view kVipBeenToPool = "BeenToPool";
            constexpr std::string_view kVipCoastersDone = "CoastersDone";
            constexpr std::string_view kVipAverageHappiness = "AverageHappiness";
            constexpr std::string_view kVipHappinessKnown = "HappinessKnown";
            constexpr std::string_view kVipGalleries = "VGsNeeded";
            constexpr std::string_view kVipGalleryExcitement = "MinVGExcitment";
            constexpr std::string_view kVipGalleriesDone = "VGsDone";
            constexpr std::string_view kVipDung = "DungTolerance";
            constexpr std::string_view kVipSpecies = "AnimalSpeciesSysName";
            constexpr std::string_view kVipAnimalsSeen = "AnimalsSeen";
            constexpr std::string_view kItemsItem = "Item";
            constexpr std::string_view kItemsStall = "Stall";
            constexpr std::string_view kItemsCounts = "ItemsBoughtMode";
            constexpr std::string_view kItemsBought = "ItemsPurchased";
            constexpr std::string_view kTheme = "Theme";
            constexpr std::string_view kThemedNeeded = "TargetNum";
            constexpr std::string_view kClassification = "Classification";
            constexpr std::string_view kForChallenge = "IsChallengeCondtion"; // Spelt so in the files
            constexpr std::string_view kItemSymbol = "SymbolName";            // Of the carried item kind an items goal names
            constexpr std::string_view kStallSymbol = "SYMBOLNAME";           // Of the stall kind
            constexpr std::string_view kSpecies = "Species";
            constexpr std::string_view kAllowBought = "AllowBought";
            constexpr std::string_view kReleased = "NumReleased";
            constexpr std::string_view kCaptured = "NumCaptured";
            constexpr std::string_view kStarted = "Started";
            constexpr std::string_view kMinGalleryExcitement = "MinVGExcitement";
            constexpr std::string_view kGalleriesSeen = "VGsExisting";
            constexpr std::string_view kGalleryVisitors = "Count";

            // Challenge attributes
            constexpr std::string_view kChallengeName = "Name";
            constexpr std::string_view kChallengeDescription = "Description";
            constexpr std::string_view kChallengeAcceptance = "AcceptanceText";
            constexpr std::string_view kChallengeCompletion = "CompletionText";
            constexpr std::string_view kChallengeId = "ChallengeId";
            constexpr std::string_view kChallengeState = "State";
            constexpr std::string_view kChallengePrizeCash = "PrizeCash";
            constexpr std::string_view kChallengePrizePublicity = "PrizePublicity";
            constexpr std::string_view kChallengePrizeResearch = "PrizeResearchBoost";
            constexpr std::string_view kChallengeTimeLimit = "TimeLimit";
            constexpr std::string_view kChallengeTimeRemaining = "TimeRemaining";
            constexpr std::string_view kChallengePostponed = "NumTimesPostponed";
            constexpr std::string_view kChallengeStartCondition = "StartCondition";
            constexpr std::string_view kChallengeOfferIn = "StartTimerCurrentInSeconds";
            constexpr std::string_view kChallengeOfferDaysFrom = "StartTimerDefaultInDays1";
            constexpr std::string_view kChallengeOfferDaysTo = "StartTimerDefaultInDays2";
            constexpr std::string_view kChallengePostponedFor = "PostponedTimer";
            constexpr std::string_view kChallengeLinkedCoasters = "LinkedCoasterConditions";
            // Campaign attributes; the attraction is the target of the voucher item the campaign hands out.
            constexpr std::string_view kCampaignKind = "CampType";
            constexpr std::string_view kCampaignMedium = "PubType";
            constexpr std::string_view kCampaignVoucher = "CarriedItem";
            constexpr std::string_view kVoucherTarget = "VoucherTarget";
            constexpr std::string_view kCampaignStart = "StartDate";
            constexpr std::string_view kCampaignEnd = "EndDate";

            // Research attributes
            constexpr std::string_view kCategoryName = "CategoryName";
            constexpr std::string_view kBudget = "Budget";
            constexpr std::string_view kCurrentLevel = "CurrentLevel";
            constexpr std::string_view kDevelopCost = "DevelopCost";
            constexpr std::string_view kIsAvailable = "IsAvailable";
            constexpr std::string_view kIsHidden = "IsHidden";
            constexpr std::string_view kIsInvented = "IsInvented";
            constexpr std::string_view kCurrentItem = "CurrentResearchItem";
            constexpr std::string_view kPreviousItem = "PreviousResearchItem";
            constexpr std::string_view kSpentOnCurrent = "MoneySpentOnCurrent";
            constexpr std::string_view kMonthlyBudget = "MonthlyBudget";
            constexpr std::string_view kPriorities = "ResearchPriorities";
            constexpr std::string_view kPriority = "Priority";
            constexpr std::string_view kSinceLastSpend = "TimeSinceLastSpend";

            // Message attributes
            constexpr std::string_view kMessages = "Messages";
            constexpr std::string_view kNextMessage = "NextMessage";
            constexpr std::string_view kMessageText = "Text";
            constexpr std::string_view kMessageTime = "Time";
            constexpr std::string_view kMessageObject = "Object";
            constexpr std::string_view kMessagePanel = "Panel";
            constexpr std::string_view kMessageObjectName = "ObjectString";
            constexpr std::string_view kMessageAward = "Type";

            // Database entry attributes
            constexpr std::string_view kOverlayFile = "OVERLAYFILENAME";
            constexpr std::string_view kSymbolName = "SYMBOLNAME";
            constexpr std::string_view kEntryAvailable = "IsAvailable";
            constexpr std::string_view kEntryHidden = "IsHidden";
            constexpr std::string_view kEntryInvented = "IsInvented";
            constexpr std::string_view kEntryTricks = "InventibleAnims";
            constexpr std::string_view kTrickClass = "InventibleAnimation";
            constexpr std::string_view kTrickName = "Name";
            constexpr std::string_view kTrickSeconds = "Duration";
            constexpr std::string_view kEntryUnlocked = "ISUNLOCKED";
            constexpr std::string_view kEntryStyleName = "SystemName"; ///< Path and queue styles' entries
            constexpr std::string_view kEntryItemName = "SymbolName";  ///< Carried items' entries

            // Graph storage layout (the value decoder's names for the parts of a graphedValue)
            constexpr std::string_view kGraphCapacity = "capacity";
            constexpr std::string_view kGraphValues = "values";

            // Overlay file name parts
            constexpr std::string_view kOvlExt = ".ovl";
            constexpr std::string_view kCommonPart = ".common";
            constexpr std::string_view kUniquePart = ".unique";

        } // namespace names

        // ---------------------------------------------------------------------------------------------------------
        // Attribute access with defaults
        // ---------------------------------------------------------------------------------------------------------

        [[nodiscard]] bool is_numeric(std::optional<const Value&> v) noexcept
        {
            return v && (v->kind() == ValueKind::Integer || v->kind() == ValueKind::Bool);
        }

        [[nodiscard]] i64 int_of(std::optional<const Value&> v, i64 def) noexcept
        {
            return is_numeric(v) ? v->as_integer() : def;
        }

        [[nodiscard]] i32 i32_of(std::optional<const Value&> v, i32 def) noexcept
        {
            return is_numeric(v) ? static_cast<i32>(v->as_integer()) : def;
        }

        [[nodiscard]] f32 float_of(std::optional<const Value&> v, f32 def) noexcept
        {
            if (!v)
                return def;
            if (v->kind() == ValueKind::Float)
                return v->as_float();
            if (v->kind() == ValueKind::Integer)
                return static_cast<f32>(v->as_integer());
            return def;
        }

        [[nodiscard]] bool bool_of(std::optional<const Value&> v, bool def) noexcept
        {
            if (!v)
                return def;
            if (v->kind() == ValueKind::Bool)
                return v->as_bool();
            if (v->kind() == ValueKind::Integer)
                return v->as_integer() != 0;
            return def;
        }

        [[nodiscard]] std::string string_of(std::optional<const Value&> v)
        {
            if (v && v->kind() == ValueKind::String)
                return std::string(v->text());
            return { };
        }

        /// The object id a reference points at, when it is non-null and present in the file.
        [[nodiscard]] std::optional<u64> ref_of(std::optional<const Value&> v, const ObjectIndex* index) noexcept
        {
            if (!v || v->kind() != ValueKind::Reference || v->as_reference() == 0)
                return std::nullopt;
            if (!index->find(v->as_reference()))
                return std::nullopt;
            return v->as_reference();
        }

        /// An integer that is either the item itself or the named field of a one-field struct.
        [[nodiscard]] std::optional<i32> item_int(const Value* item, std::string_view field) noexcept
        {
            if (is_numeric(*item))
                return static_cast<i32>(item->as_integer());
            if (item->kind() == ValueKind::Struct)
            {
                if (const auto f = item->field(field); is_numeric(f))
                    return static_cast<i32>(f->as_integer());
            }
            return std::nullopt;
        }

        [[nodiscard]] f32 load_f32(const std::byte* p) noexcept
        {
            f32 f;
            std::memcpy(&f, p, 4);
            return f;
        }
        [[nodiscard]] u32 load_u32(const std::byte* p) noexcept
        {
            u32 u;
            std::memcpy(&u, p, 4);
            return u;
        }

        /// Series from a graphed value. The value decoder yields a struct for the current layout; an older layout
        /// (capacity, count, floats with no leading marker) arrives as raw bytes and is parsed here.
        [[nodiscard]] Series series_of(std::optional<const Value&> v)
        {
            Series s;
            if (!v)
                return s;
            if (v->kind() == ValueKind::Struct)
            {
                const auto values = v->field(names::kGraphValues);
                if (!values || values->kind() != ValueKind::FloatArray)
                    return s;
                const auto f = values->floats();
                s.samples.assign(f.begin(), f.end());
                const auto cap = int_of(v->field(names::kGraphCapacity), 0);
                s.capacity = cap > 0 && cap <= 0xFFFFFFFFLL ? static_cast<u32>(cap) : 0;
            }
            else if (v->kind() == ValueKind::Raw)
            {
                const auto raw = v->raw();
                if (raw.size() < 8)
                    return s;
                const auto cap = load_u32(raw.data());
                const auto count = load_u32(raw.data() + 4);
                if (count > (raw.size() - 8) / 4 || 8 + usize { count } * 4 != raw.size())
                    return s;
                s.samples.resize(count);
                for (u32 i = 0; i < count; ++i)
                    s.samples[i] = load_f32(raw.data() + 8 + usize { i } * 4);
                s.capacity = cap;
            }
            return s;
        }

        // ---------------------------------------------------------------------------------------------------------
        // Per-section loaders
        // ---------------------------------------------------------------------------------------------------------

        Park park_of(const DecodedObject* o, const ObjectIndex* index)
        {
            using namespace names;
            Park p {
                .name = string_of(o->find(kName)),
                .scenario_name = string_of(o->find(kScenarioName)),
                .scenario_description = string_of(o->find(kScenarioDescription)),
                .objective_text = string_of(o->find(kObjectiveText)),
                .flags = {
                    .raw = static_cast<u32>(i32_of(o->find(kFlags), 0)),
                },
                .opening_minutes = i32_of(o->find(kOpening), 0),
                .closing_minutes = i32_of(o->find(kClosing), 0),
                .guest_generation_rate = float_of(o->find(kGenerationRate), 1.0f),
                .ride_intensity_preference = float_of(o->find(kIntensity), 0.5f),
                .initial_happiness = float_of(o->find(kInitialHappiness), 0.5f),
                .initial_hunger = float_of(o->find(kInitialHunger), 1.0f),
                .initial_thirst = float_of(o->find(kInitialThirst), 1.0f),
                .rating_penalty = i32_of(o->find(kRatingPenalty), 0),
                .guest_think_cycle = i32_of(o->find(kThinkCycle), 0),
                .fence_entry = ref_of(o->find(kFenceEntry), index),
                .pools_wanted = bool_of(o->find(kPools), false),
                .allow_adult_animals = bool_of(o->find(kAdultAnimals), true),
                .allow_baby_animals = bool_of(o->find(kBabyAnimals), true),
                .rescued_animals = bool_of(o->find(kRescued), false),
                .guests_in_park = series_of(o->find(kGuestsInPark)),
                .adults_in_park = series_of(o->find(kAdultsInPark)),
                .teenagers_in_park = series_of(o->find(kTeenagersInPark)),
                .children_in_park = series_of(o->find(kChildrenInPark)),
                .guests_on_way = series_of(o->find(kGuestsOnWay)),
                .ideal_guests = series_of(o->find(kIdealGuests)),
                .guest_intake = series_of(o->find(kGuestIntake)),
                .adult_appeal = series_of(o->find(kAdultAppeal)),
                .teenager_appeal = series_of(o->find(kTeenagerAppeal)),
                .children_appeal = series_of(o->find(kChildrenAppeal)),
                .assessed_entrance_fee = series_of(o->find(kAssessedFee)),
                .park_rating = series_of(o->find(kParkRating)),
                .publicity_level = series_of(o->find(kPublicity)),
            };
            if (const auto t = o->find(kBreakdownText); t && t->kind() == ValueKind::String)
            {
                p.rating_breakdown_text = std::string(t->text());
            }
            return p;
        }

        struct RequiredCounter
        {
            std::string_view name;
            i32 LedgerPeriod::* member;
        };
        struct OptionalCounter
        {
            std::string_view name;
            std::optional<i32> LedgerPeriod::* member;
        };

        constexpr std::array kRequiredCounters = {
            RequiredCounter { "FoodDrinkSales", &LedgerPeriod::food_drink_sales },
            RequiredCounter { "FoodDrinkStock", &LedgerPeriod::food_drink_stock },
            RequiredCounter { "LandPurchase", &LedgerPeriod::land_purchase },
            RequiredCounter { "Landscaping", &LedgerPeriod::landscaping },
            RequiredCounter { "LoanInterest", &LedgerPeriod::loan_interest },
            RequiredCounter { "Marketing", &LedgerPeriod::marketing },
            RequiredCounter { "Other", &LedgerPeriod::other },
            RequiredCounter { "ParkEntranceTickets", &LedgerPeriod::park_entrance_tickets },
            RequiredCounter { "PrizeMoney", &LedgerPeriod::prize_money },
            RequiredCounter { "Research", &LedgerPeriod::research },
            RequiredCounter { "RideConstruction", &LedgerPeriod::ride_construction },
            RequiredCounter { "RideRunningCosts", &LedgerPeriod::ride_running_costs },
            RequiredCounter { "RideTickets", &LedgerPeriod::ride_tickets },
            RequiredCounter { "ShopSales", &LedgerPeriod::shop_sales },
            RequiredCounter { "ShopStock", &LedgerPeriod::shop_stock },
            RequiredCounter { "StaffTraining", &LedgerPeriod::staff_training },
            RequiredCounter { "StaffWages", &LedgerPeriod::staff_wages },
        };

        constexpr std::array kOptionalCounters = {
            OptionalCounter { "PoolTickets", &LedgerPeriod::pool_tickets },
            OptionalCounter { "Billboards", &LedgerPeriod::billboards },
            OptionalCounter { "ViewingGalleryTickets", &LedgerPeriod::viewing_gallery_tickets },
        };

        [[nodiscard]] LedgerPeriod ledger_of(const Value* v)
        {
            LedgerPeriod p;
            if (v->kind() != ValueKind::Struct)
                return p;
            for (const auto& c : kRequiredCounters)
                p.*c.member = i32_of(v->field(c.name), 0);
            for (const auto& c : kOptionalCounters)
            {
                if (const auto f = v->field(c.name); is_numeric(f))
                    p.*c.member = static_cast<i32>(f->as_integer());
            }
            const auto spending = [](const Value& s) {
                using namespace names;
                return AnimalSpending {
                    .purchase_sale = i32_of(s.field(kAnimalBought), 0) + i32_of(s.field(kAnimalSold), 0),
                    .food = i32_of(s.field(kAnimalFood), 0),
                    .adoptions = i32_of(s.field(kAnimalAdoptions), 0),
                    .other = i32_of(s.field(kAnimalOther), 0),
                };
            };
            if (const auto f = v->field(names::kAnimalSpending); f && f->kind() == ValueKind::Struct)
                p.animal_spending = spending(*f);
            if (const auto f = v->field(names::kSpeciesSpending); f && f->kind() == ValueKind::List)
            {
                for (const Value& s : f->items())
                {
                    if (s.kind() == ValueKind::Struct)
                        p.species_spending.push_back({ .species = string_of(s.field(names::kSpeciesName)), .spending = spending(s) });
                }
            }
            return p;
        }

        Finance finance_of(const DecodedObject* o)
        {
            using namespace names;
            Finance f {
                .cash = i32_of(o->find(kCash), 0),
                .loan = i32_of(o->find(kLoan), 0),
                .max_loan = i32_of(o->find(kMaxLoan), 0),
                .entrance_fee = i32_of(o->find(kEntranceFee), 0),
                .interest_rate_percent = float_of(o->find(kInterest), 5.0f),
                .land_buy_cost = i32_of(o->find(kLandBuy), 0),
                .land_sell_cost = i32_of(o->find(kLandSell), 0),
                .rights_buy_cost = i32_of(o->find(kRightsBuy), 0),
                .rights_sell_cost = i32_of(o->find(kRightsSell), 0),
                .average_guest_cash = i32_of(o->find(kGuestCash), 0),
                .average_guest_bank_funds = i32_of(o->find(kGuestBank), 0),
                .flags = static_cast<u32>(i32_of(o->find(kFlags), 0)),
                .cash_less_loan = series_of(o->find(kCashLessLoan)),
                .company_value = series_of(o->find(kCompanyValue)),
                .expenditure = series_of(o->find(kExpenditure)),
                .income = series_of(o->find(kIncome)),
                .park_value = series_of(o->find(kParkValue)),
                .share_price = series_of(o->find(kSharePrice)),
                .weekly_profit = series_of(o->find(kWeeklyProfit)),
            };
            if (const auto l = o->find(kLedger); l && l->kind() == ValueKind::List)
            {
                const auto items = l->items();
                for (usize i = 0; i < std::min(items.size(), kLedgerPeriods); ++i)
                    f.ledger.push_back(ledger_of(&items[i]));
            }
            if (const auto c = o->find(kCumulative); c && c->kind() == ValueKind::Struct)
                f.cumulative = ledger_of(&*c);
            return f;
        }

        [[nodiscard]] std::optional<f32> unset_if_negative(std::optional<const Value&> v) noexcept
        {
            if (!v || v->kind() != ValueKind::Float)
                return std::nullopt;
            const f32 f = v->as_float();
            if (!(f >= 0.0f))
                return std::nullopt; // negative sentinel, also rejects NaN
            return f;
        }

        GameClock clock_of(const DecodedObject* o)
        {
            using namespace names;
            const auto mode = o->find(kDayNightMode);
            return GameClock {
                .time = float_of(o->find(kTime), 0.0f),
                .zero_time = float_of(o->find(kZeroTime), 0.0f),
                .day_night_phase = unset_if_negative(o->find(kDayNight)),
                .day_night_mode = is_numeric(mode) ? std::optional(static_cast<i32>(mode->as_integer())) : std::nullopt,
                .day_night_rendered_phase = unset_if_negative(o->find(kDayNightRendered)),
            };
        }

        [[nodiscard]] std::optional<GroupMix> group_mix_of(const DecodedObject* o)
        {
            using namespace names;
            if (!o->find(kGroupWeights[0]))
                return std::nullopt;
            GroupMix mix { .single_parent = float_of(o->find(kSingleParent), 0.0f) };
            for (usize k = 0; k < mix.weights.size(); ++k)
                mix.weights[k] = std::max(float_of(o->find(kGroupWeights[k]), 0.0f), 0.0f);
            return mix;
        }

        void load_awards_object(const DecodedObject* o, Awards* a)
        {
            using namespace names;
            a->available_mask = static_cast<u32>(i32_of(o->find(kAwardsAvailable), 0));
            a->months_before_start = i32_of(o->find(kMonthsBeforeAwards), 0);
            if (const auto arr = o->find(kAwardsArray); arr && arr->kind() == ValueKind::List)
            {
                for (const auto& cat : arr->items())
                {
                    std::vector<i32> ids;
                    std::optional<const Value&> list = cat;
                    if (cat.kind() == ValueKind::Struct)
                        list = cat.field(kAwardTypes);
                    if (list && list->kind() == ValueKind::List)
                    {
                        for (const auto& item : list->items())
                        {
                            if (const auto id = item_int(&item, kAwardType))
                                ids.push_back(*id);
                        }
                    }
                    a->earned.push_back(std::move(ids));
                }
            }
            if (const auto arr = o->find(kSettingArray); arr && arr->kind() == ValueKind::List)
            {
                for (const auto& item : arr->items())
                    a->prize_money.push_back(item_int(&item, kPrizeMoney).value_or(0));
            }
            if (const auto v = o->find(kDangerousCoaster); is_numeric(v))
                a->dangerous_coaster_events = i32_of(v, 0);
            if (const auto v = o->find(kDangerousPool); is_numeric(v))
                a->dangerous_pool_events = i32_of(v, 0);
        }

        void load_objective_object(const DecodedObject* o, ObjectiveSet* set)
        {
            using namespace names;
            set->objectives.push_back(
                Objective {
                    .difficulty = i32_of(o->find(kDifficulty), 0),
                    .objective_id = i32_of(o->find(kObjectiveId), 0),
                    .prize_id = i32_of(o->find(kPrize), 0),
                    .success = bool_of(o->find(kSuccess), false),
                });
        }

        void load_condition_object(const SaveFile* file, const DecodedObject* o, const ObjectIndex* index, ObjectiveSet* set)
        {
            using namespace names;
            Condition c {
                .class_name = std::string(o->class_name),
                .id = o->id,
                .difficulty = i32_of(o->find(kDifficulty), 0),
                .objective_id = i32_of(o->find(kObjectiveId), 0),
                .slot = i32_of(o->find(kConditionId), 0),
                .completed = bool_of(o->find(kCompleted), false),
                .months_to_hold = i32_of(o->find(kConsistant), 0),
                .start_time = float_of(o->find(kStartTime), 0.0f),
                .next_check_time = float_of(o->find(kNextCheckTime), 0.0f),
                .consistency_flags = static_cast<u32>(i32_of(o->find(kConsistantFlags), 0)),
            };
            for (const auto& [name, kind] : kConditionKinds)
            {
                if (o->class_name == name)
                    c.kind = kind;
            }
            if (const auto v = o->find(kValue); is_numeric(v))
                c.value = v->as_integer();
            if (const auto v = o->find(kGreaterThan); v && v->kind() == ValueKind::Bool)
                c.greater_than = v->as_bool();
            if (c.kind == ConditionKind::Coaster)
                c.coaster = CoasterTarget { .value = float_of(o->find(kCompareValue), 0.0f), .flags = static_cast<u32>(i32_of(o->find(kConditionFlags), 0)), .rides = i32_of(o->find(kRidesRequired), 0) };
            if (c.kind == ConditionKind::Vip)
                c.vip = VipTarget {
                    .wishes = static_cast<u32>(i32_of(o->find(kVipWishes), 0)),
                    .who = static_cast<u8>(i32_of(o->find(kVipWho), 0)),
                    .first_visit = float_of(o->find(kVipFirst), 0.0f),
                    .next_visit = float_of(o->find(kVipNext), 0.0f),
                    .retry_months = i32_of(o->find(kVipRetry), 0),
                    .months_to_stay = i32_of(o->find(kVipStay), 0),
                    .guards = i32_of(o->find(kVipGuards), 0),
                    .coasters_needed = i32_of(o->find(kVipCoasters), 0),
                    .min_excitement = float_of(o->find(kVipExcitement), 0.0f),
                    .theme = i32_of(o->find(kVipTheme), 0),
                    .scenery_needed = i32_of(o->find(kVipScenery), 0),
                    .litter_tolerance = float_of(o->find(kVipLitter), 0.0f),
                    .breakdown_tolerance = float_of(o->find(kVipBreakdowns), 0.0f),
                    .autograph_tolerance = float_of(o->find(kVipAutographs), 0.0f),
                    .target_happiness = float_of(o->find(kVipHappiness), 0.0f),
                    .met = bool_of(o->find(kVipMet), false),
                    .warned_month = bool_of(o->find(kVipWarnedMonth), false),
                    .warned_week = bool_of(o->find(kVipWarnedWeek), false),
                    .started = bool_of(o->find(kVipStarted), false),
                    .ever_visited = bool_of(o->find(kVipEverVisited), false),
                    .seen_fireworks = bool_of(o->find(kVipSeenFireworks), false),
                    .seen_scenery = bool_of(o->find(kVipSeenScenery), false),
                    .been_to_pool = bool_of(o->find(kVipBeenToPool), false),
                    .average_happiness = float_of(o->find(kVipAverageHappiness), 0.0f),
                    .happiness_known = float_of(o->find(kVipHappinessKnown), 0.0f),
                    .galleries_needed = i32_of(o->find(kVipGalleries), 0),
                    .min_gallery_excitement = float_of(o->find(kVipGalleryExcitement), 0.0f),
                    .dung_tolerance = float_of(o->find(kVipDung), 0.0f),
                    .species = string_of(o->find(kVipSpecies)),
                };
            if (const auto done = o->find(kVipCoastersDone); c.vip && done && done->kind() == ValueKind::List)
                for (const auto& ride : done->items())
                    if (const auto id = ref_of(ride, index))
                        c.vip->coasters_done.push_back(*id);
            if (const auto done = o->find(kVipGalleriesDone); c.vip && done && done->kind() == ValueKind::List)
                for (const auto& gallery : done->items())
                    if (const auto id = ref_of(gallery, index))
                        c.vip->galleries_done.push_back(*id);
            // The animals they want to see are a list of as many places as animals; each one seen fills a place.
            if (const auto seen = o->find(kVipAnimalsSeen); c.vip && seen && seen->kind() == ValueKind::List)
            {
                c.vip->animals_needed = static_cast<i32>(seen->items().size());
                c.vip->animals_seen = static_cast<i32>(std::ranges::count_if(seen->items(), [&](const auto& animal) { return ref_of(animal, index).has_value(); }));
            }
            if (c.kind == ConditionKind::ItemsBought)
            {
                // The item and stall are named by their kinds' entries.
                const auto symbol = [&](std::string_view ref, std::string_view field) {
                    const std::optional<u64> id = ref_of(o->find(ref), index);
                    if (!id)
                        return std::string { };
                    const auto entry = decode_object(file, &(*index->find(*id)));
                    return entry ? string_of(entry->find(field)) : std::string { };
                };
                c.items = ItemsTarget {
                    .counts = static_cast<ItemsTarget::Counts>(std::clamp(i32_of(o->find(kItemsCounts), 0), 0, 2)),
                    .item = symbol(kItemsItem, kItemSymbol),
                    .stall = symbol(kItemsStall, kStallSymbol),
                    .bought = i32_of(o->find(kItemsBought), 0),
                };
            }
            if (c.kind == ConditionKind::ThemedAttractions)
            {
                c.theme = i32_of(o->find(kTheme), 0);
                c.value = i32_of(o->find(kThemedNeeded), 0);
            }
            if (c.kind == ConditionKind::SceneryItems)
                c.classification = i32_of(o->find(kClassification), 0);
            using enum ConditionKind;
            if (c.kind == AnimalsOfSpecies || c.kind == AnimalSalesProfit || c.kind == AnimalsReleased)
                c.animals = AnimalTarget { .species_number = i32_of(o->find(kSpecies), -1), .bought_count = bool_of(o->find(kAllowBought), true), .done = i32_of(o->find(kReleased), 0) };
            if (c.kind == EscapedAnimals)
                c.animals = AnimalTarget { .done = i32_of(o->find(kCaptured), 0), .started = bool_of(o->find(kStarted), false) };
            if (c.kind == ViewingGalleries)
                c.gallery = GalleryTarget { .min_excitement = float_of(o->find(kMinGalleryExcitement), 0.0f) };
            if (c.kind == GalleryVisitors)
            {
                c.gallery = GalleryTarget { };
                if (const auto seen = o->find(kGalleriesSeen); seen && seen->kind() == ValueKind::List)
                {
                    for (const Value& g : seen->items())
                        c.gallery->visitors += g.kind() == ValueKind::Struct ? i32_of(g.field(kGalleryVisitors), 0) : 0;
                }
            }
            if (bool_of(o->find(kForChallenge), false))
                c.challenge = i32_of(o->find(kChallengeId), 0);
            set->conditions.push_back(std::move(c));
        }

        void load_challenge_object(const DecodedObject* o, ObjectiveSet* set)
        {
            using namespace names;
            set->challenges.push_back(
                Challenge {
                    .name_key = string_of(o->find(kChallengeName)),
                    .description_key = string_of(o->find(kChallengeDescription)),
                    .acceptance_key = string_of(o->find(kChallengeAcceptance)),
                    .completion_key = string_of(o->find(kChallengeCompletion)),
                    .challenge_id = i32_of(o->find(kChallengeId), 0),
                    .state = static_cast<ChallengeState>(std::clamp(i32_of(o->find(kChallengeState), 0), 0, static_cast<i32>(ChallengeState::Declined))),
                    .prize_cash = i32_of(o->find(kChallengePrizeCash), 0),
                    .prize_publicity = i32_of(o->find(kChallengePrizePublicity), 0),
                    .prize_research_boost = i32_of(o->find(kChallengePrizeResearch), 0),
                    .time_limit = float_of(o->find(kChallengeTimeLimit), 0.0f),
                    .time_remaining = float_of(o->find(kChallengeTimeRemaining), 0.0f),
                    .times_postponed = i32_of(o->find(kChallengePostponed), 0),
                    .start_condition = i32_of(o->find(kChallengeStartCondition), 0),
                    .offer_in = float_of(o->find(kChallengeOfferIn), 0.0f),
                    .offer_days = { i32_of(o->find(kChallengeOfferDaysFrom), 0), i32_of(o->find(kChallengeOfferDaysTo), 0) },
                    .postponed_for = float_of(o->find(kChallengePostponedFor), 0.0f),
                    .linked_coasters = i32_of(o->find(kChallengeLinkedCoasters), 1) != 0,
                });
        }

        void load_campaign_object(const SaveFile* file, const DecodedObject* o, const ObjectIndex* index, std::vector<Campaign>* campaigns)
        {
            using namespace names;
            const i32 kind = i32_of(o->find(kCampaignKind), -1);
            if (kind < 0 || static_cast<usize>(kind) >= kCampaignKinds)
                return;
            Campaign c {
                .kind = static_cast<CampaignKind>(kind),
                .medium = i32_of(o->find(kCampaignMedium), 0),
                .start = float_of(o->find(kCampaignStart), 0.0f),
                .end = float_of(o->find(kCampaignEnd), 0.0f),
            };
            if (const std::optional<u64> voucher = ref_of(o->find(kCampaignVoucher), index))
                if (const auto item = decode_object(file, &(*index->find(*voucher))))
                    c.attraction = ref_of(item->find(kVoucherTarget), index);
            campaigns->push_back(c);
        }

        void load_category_object(const DecodedObject* o, ResearchState* r)
        {
            using namespace names;
            ResearchCategory c {
                .name = string_of(o->find(kCategoryName)),
                .budget = float_of(o->find(kBudget), 0.0f),
                .current_level = float_of(o->find(kCurrentLevel), 0.0f),
                .develop_cost = float_of(o->find(kDevelopCost), 0.0f),
                .available = bool_of(o->find(kIsAvailable), false),
                .hidden = bool_of(o->find(kIsHidden), false),
            };
            if (const auto v = o->find(kIsInvented); v && v->kind() == ValueKind::Bool)
                c.invented = v->as_bool();
            r->categories.push_back(std::move(c));
        }

        void load_simple_research_object(const DecodedObject* o, const ObjectIndex* index, ResearchState* r)
        {
            using namespace names;
            r->has_simple_research = true;
            r->current_item = ref_of(o->find(kCurrentItem), index);
            r->previous_item = ref_of(o->find(kPreviousItem), index);
            r->money_spent_on_current = i32_of(o->find(kSpentOnCurrent), 0);
            r->monthly_budget = i32_of(o->find(kMonthlyBudget), 0);
            r->time_since_last_spend = float_of(o->find(kSinceLastSpend), 0.0f);
            if (const auto p = o->find(kPriorities); p && p->kind() == ValueKind::List)
            {
                for (const auto& item : p->items())
                {
                    if (item.kind() == ValueKind::Float)
                        r->priorities.push_back(item.as_float());
                    else if (item.kind() == ValueKind::Struct)
                        r->priorities.push_back(float_of(item.field(kPriority), 0.0f));
                }
            }
        }

        [[nodiscard]] std::string lower_ascii(std::string_view s)
        {
            std::string out(s);
            for (auto& c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        [[nodiscard]] bool ends_with_ci(std::string_view s, std::string_view suffix) noexcept
        {
            if (s.size() < suffix.size())
                return false;
            const auto tail = s.substr(s.size() - suffix.size());
            for (usize i = 0; i < suffix.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(tail[i])) != std::tolower(static_cast<unsigned char>(suffix[i])))
                {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] AssetKind kind_of_entry(std::string_view cls) noexcept
        {
            if (cls == names::kSceneryEntryClass)
                return AssetKind::Scenery;
            if (cls == names::kAttractionEntryClass)
                return AssetKind::Attraction;
            if (cls == names::kAnimalSpeciesEntryClass)
                return AssetKind::AnimalSpecies;
            if (cls == names::kPathTypeEntryClass)
                return AssetKind::PathType;
            if (cls == names::kQueueTypeEntryClass)
                return AssetKind::QueueType;
            if (cls == names::kCarriedItemEntryClass)
                return AssetKind::CarriedItem;
            return AssetKind::Other;
        }

        enum class Role : u8
        {
            None,
            Park,
            Money,
            Clock,
            Awards,
            Objective,
            Condition,
            Challenge,
            Campaign,
            Category,
            SimpleResearch,
            Console,
            DatabaseEntry,
            Particle,
            GroupMix,
        };

        [[nodiscard]] Role role_of(const Class* c)
        {
            using namespace names;
            const auto n = c->name;
            if (n == kParkClass)
                return Role::Park;
            if (n == kMoneyClass)
                return Role::Money;
            if (n == kClockClass)
                return Role::Clock;
            if (n == kAwardsClass)
                return Role::Awards;
            if (n == kGroupMixClass)
                return Role::GroupMix;
            if (n == kObjectiveClass)
                return Role::Objective;
            if (n == kChallengeClass)
                return Role::Challenge;
            if (n == kCampaignClass)
                return Role::Campaign;
            if (n == kResearchCategoryClass)
                return Role::Category;
            if (n == kSimpleResearchClass)
                return Role::SimpleResearch;
            if (n == kMessageConsoleClass)
                return Role::Console;
            if (n.size() > kDatabaseEntrySuffix.size() && n.ends_with(kDatabaseEntrySuffix))
                return Role::DatabaseEntry;
            if (n.starts_with(kParticlePrefix))
                return Role::Particle;
            for (const auto& a : c->attributes)
            {
                if (a.name == kConditionId)
                    return Role::Condition;
            }
            return Role::None;
        }

        void load_entry_object(const DecodedObject* o, RequiredContent* content)
        {
            using namespace names;
            const auto overlay = o->find(kOverlayFile);
            std::optional<std::string> stem;
            if (overlay && overlay->kind() == ValueKind::String)
                stem = normalise_overlay_stem(overlay->text());
            const AssetKind kind = kind_of_entry(o->class_name);
            const bool style = kind == AssetKind::PathType || kind == AssetKind::QueueType;
            if (style || kind == AssetKind::CarriedItem)
                stem = std::string { };
            if (!stem)
            {
                ++content->entries_without_overlay;
                return;
            }
            content->entries.push_back(
                AssetRequirement {
                    .kind = kind,
                    .class_name = std::string(o->class_name),
                    .overlay_stem = std::move(*stem),
                    .symbol = string_of(o->find(
                        style                                ? kEntryStyleName
                            : kind == AssetKind::CarriedItem ? kEntryItemName
                                                             : kSymbolName)),
                    .available = bool_of(o->find(kEntryAvailable), false),
                    .hidden = bool_of(o->find(kEntryHidden), false),
                    .invented = bool_of(o->find(kEntryInvented), false),
                    .unlocked = bool_of(o->find(kEntryUnlocked), false),
                    .id = o->id,
                });
        }

        void load_console(const SaveFile* file, const DecodedObject* o, const ObjectIndex* index, MessageLog* log)
        {
            using namespace names;
            const auto list = o->find(kMessages);
            if (!list || list->kind() != ValueKind::List)
                return;
            const auto slots = list->items();
            log->ring_size = slots.size();
            log->next_write = i32_of(o->find(kNextMessage), 0);
            for (const auto slot : ring_order(slots.size(), log->next_write))
            {
                const auto& ref = slots[slot];
                if (ref.kind() != ValueKind::Reference || ref.as_reference() == 0)
                    continue;
                const auto target = index->find(ref.as_reference());
                if (!target)
                    continue;
                const auto decoded = decode_object(file, &*target);
                if (!decoded)
                    continue;
                const auto text = decoded->find(kMessageText);
                const auto time = decoded->find(kMessageTime);
                if (!text && !time)
                    continue; // not a message entry
                Message m {
                    .id = decoded->id,
                    .class_name = std::string(decoded->class_name),
                    .text_key = string_of(text),
                    .time = float_of(time, 0.0f),
                    .object = ref_of(decoded->find(kMessageObject), index),
                    .object_name = string_of(decoded->find(kMessageObjectName)),
                };
                if (const auto p = decoded->find(kMessagePanel); is_numeric(p))
                    m.panel = i32_of(p, 0);
                if (const auto a = decoded->find(kMessageAward); is_numeric(a))
                    m.award = i32_of(a, 0);
                log->ordered.push_back(std::move(m));
            }
        }

    } // namespace

    // ---------------------------------------------------------------------------------------------------------
    // Public helpers
    // ---------------------------------------------------------------------------------------------------------

    void Series::push(f32 v)
    {
        samples.insert(samples.begin(), v);
        if (capacity > 0 && samples.size() > capacity)
            samples.resize(capacity);
    }

    i64 LedgerPeriod::raw_sum() const noexcept
    {
        i64 sum = 0;
        for (const auto& c : kRequiredCounters)
            sum += this->*c.member;
        for (const auto& c : kOptionalCounters)
            sum += (this->*c.member).value_or(0);
        if (animal_spending)
            sum += i64 { animal_spending->purchase_sale } + animal_spending->food + animal_spending->adoptions + animal_spending->other;
        return sum;
    }

    CalendarDate GameClock::split(f32 units) noexcept
    {
        if (!(units > 0.0f) || !std::isfinite(units))
            return { };
        const f64 u = units;
        const f64 years = std::floor(u / kUnitsPerYear);
        const f64 in_year = std::fmod(u, static_cast<f64>(kUnitsPerYear));
        const f64 in_month = std::fmod(in_year, static_cast<f64>(kUnitsPerMonth));
        const auto month = std::min(static_cast<i32>(in_year / kUnitsPerMonth), 7);
        return CalendarDate {
            .year = years >= 9.0e18 ? i64 { 9'000'000'000'000'000'000 } : static_cast<i64>(years),
            .month = month,
            .week = static_cast<i32>(in_month / kUnitsPerWeek),
            .into_week = static_cast<f32>(std::fmod(in_month, static_cast<f64>(kUnitsPerWeek))),
            .day = static_cast<i32>(in_month * kDaysInMonth[static_cast<usize>(month)] / kUnitsPerMonth) + 1,
        };
    }

    std::vector<const Condition*> ObjectiveSet::conditions_for(i32 difficulty, i32 objective_id) const
    {
        std::vector<const Condition*> out;
        for (const auto& c : conditions)
        {
            if (c.difficulty == difficulty && c.objective_id == objective_id)
                out.push_back(&c);
        }
        std::stable_sort(out.begin(), out.end(), [](const Condition* a, const Condition* b) { return a->slot < b->slot; });
        return out;
    }

    std::vector<usize> ring_order(usize count, i64 next_write)
    {
        std::vector<usize> out;
        if (count == 0)
            return out;
        const usize start = next_write >= 0 && static_cast<u64>(next_write) < count ? static_cast<usize>(next_write) : 0;
        out.reserve(count);
        for (usize i = 0; i < count; ++i)
            out.push_back((start + i) % count);
        return out;
    }

    usize RequiredContent::invented_count() const noexcept
    {
        return static_cast<usize>(std::count_if(entries.begin(), entries.end(), [](const AssetRequirement& r) { return r.invented; }));
    }

    std::optional<std::string> normalise_overlay_stem(std::string_view raw)
    {
        std::string out;
        usize i = 0;
        while (i < raw.size())
        {
            usize j = i;
            while (j < raw.size() && raw[j] != '/' && raw[j] != '\\')
                ++j;
            const auto part = raw.substr(i, j - i);
            i = j + 1;
            if (part.empty() || part == ".")
                continue;
            if (part == "..")
                return std::nullopt;
            // A part containing a NUL or a drive-like colon is not a plain relative name.
            if (part.find('\0') != std::string_view::npos || part.find(':') != std::string_view::npos)
                return std::nullopt;
            if (!out.empty())
                out += '/';
            out += part;
        }
        if (ends_with_ci(out, names::kOvlExt))
        {
            out.resize(out.size() - names::kOvlExt.size());
            if (ends_with_ci(out, names::kCommonPart))
                out.resize(out.size() - names::kCommonPart.size());
            else if (ends_with_ci(out, names::kUniquePart))
                out.resize(out.size() - names::kUniquePart.size());
        }
        if (out.empty())
            return std::nullopt;
        return out;
    }

    const OverlayResolver::Listing& OverlayResolver::list(const fs::path* dir)
    {
        auto [it, inserted] = cache_.try_emplace(dir->string());
        if (!inserted)
            return it->second;
        std::error_code ec;
        fs::directory_iterator iter(*dir, fs::directory_options::skip_permission_denied, ec);
        if (ec)
            return it->second;
        it->second.ok = true;
        for (const fs::directory_iterator end; iter != end; iter.increment(ec))
        {
            if (ec)
                break;
            auto name = iter->path().filename().string();
            auto key = lower_ascii(name);
            it->second.by_lower[std::move(key)].push_back(std::move(name));
        }
        for (auto& [_, v] : it->second.by_lower)
            std::sort(v.begin(), v.end());
        return it->second;
    }

    std::vector<OverlayResolver::Candidate> OverlayResolver::candidates(const fs::path* dir, std::string_view name)
    {
        std::vector<Candidate> out;
        const auto& l = list(dir);
        if (!l.ok)
            return out;
        const auto it = l.by_lower.find(lower_ascii(name));
        if (it == l.by_lower.end())
            return out;
        for (const auto& real : it->second)
        {
            if (real == name)
                out.emplace_back(real, true);
        }
        for (const auto& real : it->second)
        {
            if (real != name)
                out.emplace_back(real, false);
        }
        return out;
    }

    std::optional<OverlayFiles> OverlayResolver::descend(const fs::path* dir, std::span<const std::string_view> parts, bool exact)
    {
        if (parts.size() > 1)
        {
            // Directories that differ only by case can coexist on a case-sensitive file system, so try each.
            for (const auto& [real, same] : candidates(dir, parts.front()))
            {
                const fs::path child = *dir / real;
                if (auto r = descend(&child, parts.subspan(1), exact && same))
                    return r;
            }
            return std::nullopt;
        }
        const std::string base(parts.front());
        const auto common = candidates(dir, base + std::string(names::kCommonPart) + std::string(names::kOvlExt));
        if (common.empty())
            return std::nullopt;
        OverlayFiles out {
            .common = *dir / common.front().name,
            .exact_case = exact && common.front().exact,
        };
        const auto unique = candidates(dir, base + std::string(names::kUniquePart) + std::string(names::kOvlExt));
        if (!unique.empty())
        {
            out.unique = *dir / unique.front().name;
            out.exact_case = out.exact_case && unique.front().exact;
        }
        return out;
    }

    std::optional<OverlayFiles> OverlayResolver::resolve(std::string_view stem)
    {
        const auto norm = normalise_overlay_stem(stem);
        if (!norm)
            return std::nullopt;
        std::vector<std::string_view> parts;
        for (usize i = 0; i <= norm->size();)
        {
            const auto j = norm->find('/', i);
            const auto end = j == std::string::npos ? norm->size() : j;
            parts.emplace_back(std::string_view(*norm).substr(i, end - i));
            i = end + 1;
        }
        return descend(&root_, parts, true);
    }

    std::optional<fs::path> resolve_overlay(const fs::path* install_root, std::string_view stem)
    {
        OverlayResolver r(*install_root);
        if (auto f = r.resolve(stem))
            return std::move(f->common);
        return std::nullopt;
    }

    ContentReport check_content(const RequiredContent* content, const fs::path* install_root)
    {
        ContentReport rep;
        OverlayResolver resolver(*install_root);
        std::set<std::string> missing;
        std::unordered_map<std::string, std::optional<OverlayFiles>> memo;
        for (const auto& e : content->entries)
        {
            if (e.overlay_stem.empty())
                continue; // a path or queue style, which names no overlay
            ++rep.entries;
            auto it = memo.find(e.overlay_stem);
            if (it == memo.end())
                it = memo.emplace(e.overlay_stem, resolver.resolve(e.overlay_stem)).first;
            if (!it->second)
            {
                ++rep.missing;
                missing.insert(e.overlay_stem);
                continue;
            }
            ++rep.resolved;
            if (it->second->exact_case)
                ++rep.exact_case;
            if (it->second->unique)
                ++rep.with_unique;
        }
        rep.missing_stems.assign(missing.begin(), missing.end());
        return rep;
    }

    std::expected<ParkModel, Error> load_park(const SaveFile* file, const ObjectIndex* index)
    {
        std::vector<Role> roles(file->classes.size());
        for (usize i = 0; i < file->classes.size(); ++i)
            roles[i] = role_of(&file->classes[i]);

        ParkModel m;
        std::optional<const Object&> console;
        for (const auto& obj : file->objects)
        {
            if (obj.class_index >= roles.size())
                continue;
            const Role role = roles[obj.class_index];
            if (role == Role::None)
                continue;
            if (role == Role::Particle)
            {
                ++m.particle_objects;
                continue;
            }
            if (role == Role::Park && m.has_park)
                continue;
            if (role == Role::Money && m.has_finance)
                continue;
            if (role == Role::Clock && m.has_clock)
                continue;
            if (role == Role::Awards && m.has_awards)
                continue;
            if (role == Role::GroupMix && m.group_mix)
                continue;
            if (role == Role::Console)
            {
                if (!console)
                    console = obj;
                continue;
            }
            if (role == Role::SimpleResearch && m.research.has_simple_research)
                continue;

            const auto decoded = decode_object(file, &obj);
            if (!decoded)
                return std::unexpected(decoded.error());
            switch (role)
            {
                case Role::Park:
                    m.park = park_of(&*decoded, index);
                    if (std::optional<const Object&> fence = m.park.fence_entry ? index->find(*m.park.fence_entry) : std::nullopt)
                    {
                        if (const auto entry = decode_object(file, &*fence))
                        {
                            m.park.fence_symbol = string_of(entry->find("SYMBOLNAME"));
                            m.park.fence_overlay = string_of(entry->find("OVERLAYFILENAME"));
                        }
                    }
                    m.has_park = true;
                    break;
                case Role::Money:
                    m.finance = finance_of(&*decoded);
                    m.has_finance = true;
                    break;
                case Role::Clock:
                    m.clock = clock_of(&*decoded);
                    m.has_clock = true;
                    break;
                case Role::Awards:
                    load_awards_object(&*decoded, &m.awards);
                    m.has_awards = true;
                    break;
                case Role::GroupMix:
                    m.group_mix = group_mix_of(&*decoded);
                    break;
                case Role::Objective:
                    load_objective_object(&*decoded, &m.objectives);
                    break;
                case Role::Condition:
                    load_condition_object(file, &*decoded, index, &m.objectives);
                    break;
                case Role::Challenge:
                    load_challenge_object(&*decoded, &m.objectives);
                    break;
                case Role::Campaign:
                    load_campaign_object(file, &*decoded, index, &m.campaigns);
                    break;
                case Role::Category:
                    load_category_object(&*decoded, &m.research);
                    break;
                case Role::SimpleResearch:
                    load_simple_research_object(&*decoded, index, &m.research);
                    break;
                case Role::DatabaseEntry:
                {
                    load_entry_object(&*decoded, &m.content);
                    // An attraction entry lists the show tricks of its kind, with how far the park has researched them.
                    const auto listed = decoded->find(names::kEntryTricks);
                    for (const Value& item : listed && listed->kind() == ValueKind::List ? listed->items() : std::span<const Value> { })
                    {
                        const auto target = item.kind() == ValueKind::Reference ? index->find(item.as_reference()) : std::nullopt;
                        if (!target)
                            continue;
                        const auto trick = decode_object(file, &*target);
                        if (!trick || trick->class_name != names::kTrickClass)
                            continue;
                        std::string name = string_of(trick->find(names::kTrickName));
                        if (name.empty() || std::ranges::contains(m.content.tricks, name, &ShowTrick::name))
                            continue;
                        m.content.tricks.push_back({ .name = std::move(name), .seconds = std::max(float_of(trick->find(names::kTrickSeconds), 0.0f), 0.0f), .hidden = bool_of(trick->find(names::kEntryHidden), false), .available = bool_of(trick->find(names::kEntryAvailable), false), .invented = bool_of(trick->find(names::kEntryInvented), false) });
                    }
                    break;
                }
                case Role::None:
                case Role::Console:
                case Role::Particle:
                    break;
            }
        }
        // Animal goals number their species by the park's species in name order, whatever the case.
        std::vector<std::string_view> species;
        for (const AssetRequirement& e : m.content.entries)
        {
            if (e.kind == AssetKind::AnimalSpecies)
                species.push_back(e.symbol);
        }
        std::ranges::sort(species, strings::LessIgnoringCase { });
        for (Condition& c : m.objectives.conditions)
        {
            if (c.animals && c.animals->species_number >= 0 && std::cmp_less(c.animals->species_number, species.size()))
                c.animals->species = species[static_cast<usize>(c.animals->species_number)];
        }
        if (console)
        {
            const auto decoded = decode_object(file, &*console);
            if (!decoded)
                return std::unexpected(decoded.error());
            load_console(file, &*decoded, index, &m.messages);
        }
        return m;
    }

    std::vector<std::string> validate(const ParkModel* m)
    {
        std::vector<std::string> out;
        const auto add = [&](std::string s) { out.push_back(std::move(s)); };
        const auto check_series = [&](const char* label, const Series& s) {
            if (s.capacity > 0 && s.samples.size() > s.capacity)
                add(std::format("{}: more samples than capacity", label));
            for (const f32 v : s.samples)
            {
                if (!std::isfinite(v))
                {
                    add(std::format("{}: non-finite sample", label));
                    break;
                }
            }
        };
        if (!m->has_park)
            add("no park object");
        if (!m->has_finance)
            add("no money object");
        if (!m->has_clock)
            add("no game time object");

        const Park& p = m->park;
        for (const f32 v : p.park_rating.samples)
        {
            if (std::isfinite(v) && (v < 0.0f || v > kMaxParkRating))
            {
                add("park rating sample outside 0..1000");
                break;
            }
        }
        if (p.opening_minutes < 0 || p.opening_minutes >= kMinutesPerDay)
            add("opening time outside a day");
        if (p.closing_minutes < 0 || p.closing_minutes >= kMinutesPerDay)
            add("closing time outside a day");
        check_series("guests_in_park", p.guests_in_park);
        check_series("park_rating", p.park_rating);
        check_series("publicity_level", p.publicity_level);
        check_series("park_value", m->finance.park_value);
        check_series("cash_less_loan", m->finance.cash_less_loan);
        check_series("income", m->finance.income);
        check_series("expenditure", m->finance.expenditure);

        const Finance& f = m->finance;
        if (f.loan < 0)
            add("negative loan");
        if (f.max_loan > 0 && f.loan > f.max_loan)
            add("loan above maximum loan");
        if (!std::isfinite(f.interest_rate_percent))
            add("non-finite interest rate");

        if (!std::isfinite(m->clock.time) || m->clock.time < 0.0f)
            add("clock time not a non-negative number");
        for (const auto& o : m->objectives.objectives)
        {
            if (!o.prize_in_range())
                add("objective prize id outside 0..9");
        }
        for (const auto& c : m->objectives.conditions)
        {
            if (c.slot < 0 || c.slot > 7)
                add("condition slot outside 0..7");
        }
        return out;
    }

} // namespace rct3::save::model
