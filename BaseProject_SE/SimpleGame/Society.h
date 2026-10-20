#pragma once
#include "Actor.h"
#include <map>
#include <set>
#include <deque>
#include <vector>
#include <string>

namespace ash
{
    // First-release tuning is centralized here; no external service is required.
    namespace SocietyConfig
    {
        constexpr int StreamRadius = 3;
        constexpr double PlayerSpeed = 3.3;
        constexpr int VillageCount = 7, StartingPopulation = 30, HouseCapacity = 81;
        constexpr int InitialFood = 5, InitialCoins = 10, MaxStock = 1000000;
        constexpr int KillGood = 2, TradeGood = 1, AttackHarm = 3, LootHarm = 5;
        constexpr int TradeRelation = 2, AttackRelation = -10, LootRelation = -20;
        constexpr int InitialHunger = 55, HungerVariation = 3;
        constexpr int FoodPrice = 1, EatAt = 60, EatRecovery = 30;
        constexpr double DecisionSeconds = .5, HungerSeconds = 10, WorkSeconds = 10;
        constexpr double TradeScoreSeconds = 60, AttackScoreSeconds = 5;
        constexpr double InteractionRange = 2.3, WalkSpeed = 1.5, ActionSeconds = 2;
        constexpr int Damage = 8, NPCHealth = 60, JournalLimit = 256;
        constexpr double DangerRange = 4, CombatRange = 1.5;
    } // namespace SocietyConfig
    enum class SocialRole
    {
        Resident,
        Producer,
        Merchant,
        Guard,
        Raider,
        Outlaw,
        Opportunist
    };
    enum class SocialAction
    {
        Rest,
        Walk,
        Work,
        Trade,
        Flee,
        Fight,
        Eat,
        Dead,
        Explore,
        Return,
        Build,
        Train,
        Deliver,
        Migrate
    };
    const char* RoleName(SocialRole role);
    const char* ActionName(SocialAction action);

    struct Inventory
    {
        int food = SocietyConfig::InitialFood, coins = SocietyConfig::InitialCoins;
    };

    enum class CitizenGoal
    {
        None,
        Explore,
        Return,
        Build,
        Train,
        Recover
    };
    const char* GoalName(CitizenGoal goal);

    struct VillageReport
    {
        int tendency = 0, level = 1, population = 30;
        double observed = 0;
    };

    struct VillageLetter
    {
        std::uint64_t id = 0;
        Key from{}, to{};
        double remaining = 0;
        std::map<Key, VillageReport> reports;
    };

    const char* TendencyName(int tendency);

    struct VillageProgress
    {
        int level = 1, materials = 0, construction = 0;
        int tendency = 0;
        double postClock = 0, courierClock = 0;
        unsigned dispatch = 0;
    };

    struct SocialNPC
    {
        int preference = 0, house = -1;
        int journey = 0, reservedHouse = -1;
        Key journeyVillage{};
        double migrationDelay = 45;
        std::map<Key, VillageReport> knowledge, cargo;
        std::vector<Position> journeyPath;
        size_t journeyStep = 0;
        int level = 1, experience = 0, materials = 0, expeditions = 0;
        double fatigue = 0, goalTime = 0, planDelay = 0, lastExperienceTrade = -30;
        CitizenGoal ambition = CitizenGoal::None;
        Position destination;
        std::uint64_t choices = 0;
        SocialRole role = SocialRole::Resident;
        SocialAction action = SocialAction::Rest;
        bool native = false;
        std::uint64_t birthLife = 0, target = 0;
        int health = SocietyConfig::NPCHealth;
        double hunger = 0, hungerClock = 0, work = 0, cooldown = 0, decision = 0;
        Inventory inventory;
        std::map<std::uint64_t, int> relations; // ID 0 is the player.
        Position home, goal, waypoint;
        bool hasWaypoint = false, hasGoal = false;
        double lastTradeScore = -60, lastAttackScore = -5;
    };

    struct LifeRecord
    {
        std::uint64_t id = 1, successor = 0;
        int good = 0, harm = 0, kills = 0, trades = 0, attacks = 0, loots = 0;
    };

    struct SocialEvent
    {
        std::uint64_t id = 0, life = 0, actor = 0, target = 0;
        double time = 0;
        Key region;
        std::string text;
    };

    struct SocietyState
    {
        bool initialized = false;
        int settlementLayout = 0;
        std::uint64_t nextLetter = 1;
        std::vector<VillageLetter> letters;
        double networkClock = 0;
        std::set<Key> villages;
        std::map<Key, VillageProgress> development;
        double time = 0;
        std::uint64_t random = 2026, nextEvent = 1, nextMonster = 1;
        LifeRecord life;
        Inventory player;
        std::vector<LifeRecord> history;
        std::deque<SocialEvent> events;
    };

    inline int CitizenMaxHealth(const SocialNPC& npc)
    {
        return SocietyConfig::NPCHealth + (npc.level - 1) * 5;
    }

    inline int CitizenDamage(const SocialNPC& npc)
    {
        return SocietyConfig::Damage + (npc.level - 1) * 2;
    }

    SocialRole InheritedRole(const LifeRecord& life);
} // namespace ash
