#include "stdafx.h"
#include "Game.h"
#include <algorithm>
#include <cmath>

namespace ash
{
    const char* GoalName(CitizenGoal goal)
    {
        const char* names[] = {"생업", "자원 탐험", "마을 귀환", "마을 확장", "자기 수련", "회복"};
        return names[static_cast<int>(goal)];
    }

    int Game::VillageLevel(Key key) const
    {
        const auto village = society_.development.find(VillageKey(key));
        return village == society_.development.end() ? 1 : village->second.level;
    }

    void Game::GainCitizenExperience(NPCActor& npc, int amount)
    {
        auto& a = npc.social;
        if (a.health <= 0 || a.level >= 20)
            return;
        a.experience += amount;
        while (a.level < 20 && a.experience >= 20 + a.level * 10)
        {
            a.experience -= 20 + a.level * 10;
            ++a.level;
            a.health = std::min(CitizenMaxHealth(a), a.health + 5);
            SocialEventLog("citizen_level level=" + std::to_string(a.level), npc.id, 0, npc.pos);
        }
        if (a.level == 20)
            a.experience = 0;
    }

    bool Game::PursueCitizenGoal(NPCActor& n)
    {
        auto& a = n.social;
        if (TryStartMigration(n))
            return true;
        // Hostile successors retain their raid/assault priorities.
        if (a.role == SocialRole::Raider || a.role == SocialRole::Outlaw ||
            a.role == SocialRole::Opportunist)
            return false;
        const Key home = VillageKey({a.home.cx, a.home.cy});
        if (!society_.villages.count(home))
            return false;
        auto& village = society_.development[home];
        constexpr double tick = SocietyConfig::DecisionSeconds;
        auto distance = [&](const Position& p)
        {
            return std::hypot(DX(p, n.pos), DY(p, n.pos));
        };
        auto random = [&]()
        {
            return Hash(static_cast<Coord>(n.id), static_cast<Coord>(++a.choices)) ^ farming_.seed;
        };
        auto finish = [&]()
        {
            a.ambition = CitizenGoal::None;
            a.goalTime = 0;
            a.planDelay = 8 + double(random() % 20);
            a.hasGoal = a.hasWaypoint = false;
            a.target = 0;
        };
        auto go = [&](const Position& p, SocialAction action)
        {
            if (a.goal.cx != p.cx || a.goal.cy != p.cy || a.goal.x != p.x || a.goal.y != p.y)
                a.hasWaypoint = false;
            a.goal = p;
            a.hasGoal = distance(p) > .2;
            a.target = 0;
            SetSocialAction(n, action);
        };
        if (a.ambition != CitizenGoal::None && a.ambition != CitizenGoal::Recover &&
            a.health < CitizenMaxHealth(a) / 2)
        {
            a.ambition = CitizenGoal::Recover;
            a.goalTime = a.work = 0;
            a.hasGoal = a.hasWaypoint = false;
            SocialEventLog("citizen_goal goal=회복 village=" + std::to_string(home.first) + "," +
                               std::to_string(home.second),
                           n.id,
                           0,
                           n.pos);
        }
        if (a.ambition == CitizenGoal::None)
        {
            a.planDelay = std::max(0.0, a.planDelay - tick);
            if (a.fatigue >= 75 || a.health < CitizenMaxHealth(a) / 2)
                a.ambition = CitizenGoal::Recover;
            else if (a.planDelay > 0)
                return false;
            else
            {
                // Needs and personality compete; a chosen project remains committed until
                // completion.
                const auto roll = random();
                const int curiosity =
                    int((Hash(n.id, 17) ^ farming_.seed) % 30) + std::min(20, n.traits.curiosity);
                const int diligence =
                    int((Hash(n.id, 31) ^ farming_.seed) % 30) + std::min(20, n.traits.kindness);
                int best = 30 + int(roll % 25) + (village.tendency == 4 ? 15 : 0) +
                           (village.tendency == 1 && a.role == SocialRole::Merchant ? 15 : 0);
                a.ambition = CitizenGoal::None;
                auto consider = [&](CitizenGoal goal, int score)
                {
                    if (score > best)
                    {
                        best = score;
                        a.ambition = goal;
                    }
                };
                if (a.inventory.food >= 2 && a.fatigue < 65)
                    consider(CitizenGoal::Explore,
                             25 + curiosity + int((roll >> 8) % 30) +
                                 ((village.tendency == 3 || village.tendency == 5) ? 15 : 0) +
                                 (village.materials < 12 ? 18 : 0));
                if (village.level < 5 && village.materials >= 2)
                    consider(CitizenGoal::Build,
                             40 + diligence + int((roll >> 16) % 25) +
                                 (village.tendency == 0 ? 15 : 0));
                if (a.level < 20 && a.inventory.food >= 2)
                    consider(CitizenGoal::Train,
                             20 + int((roll >> 24) % 35) + (a.role == SocialRole::Guard ? 25 : 0) +
                                 (village.tendency == 2 ? 15 : 0));
                if (a.inventory.food < 3 && a.role == SocialRole::Producer)
                    a.ambition = CitizenGoal::None;
                if (a.ambition == CitizenGoal::None)
                {
                    a.planDelay = 10 + double(roll % 15);
                    return false;
                }
            }
            a.goalTime = 0;
            a.work = 0;
            a.hasGoal = a.hasWaypoint = false;
            if (a.ambition == CitizenGoal::Explore)
            {
                // Search loaded neighboring wilderness only; never invent offscreen rewards.
                bool found = false;
                std::uint64_t best = 0;
                for (const auto& chunk : chunks_)
                {
                    if (IsVillage(chunk.first) || std::abs(chunk.first.first - n.pos.cx) > 1 ||
                        std::abs(chunk.first.second - n.pos.cy) > 1)
                        continue;
                    const auto score = Hash(chunk.first.first + Coord(n.id),
                                            chunk.first.second + Coord(a.choices)) ^
                                       farming_.seed;
                    if (!found || score > best)
                    {
                        best = score;
                        found = true;
                        a.destination = Position{};
                        a.destination.cx = chunk.first.first;
                        a.destination.cy = chunk.first.second;
                        a.destination.x = 7.5;
                        a.destination.y = 7.5;
                    }
                }
                if (!found)
                {
                    finish();
                    return false;
                }
            }
            SocialEventLog(std::string("citizen_goal goal=") + GoalName(a.ambition) + " village=" +
                               std::to_string(home.first) + "," + std::to_string(home.second) +
                               " food=" + std::to_string(a.inventory.food) + " fatigue=" +
                               std::to_string(a.fatigue) + " health=" + std::to_string(a.health) +
                               " village_materials=" + std::to_string(village.materials),
                           n.id,
                           0,
                           n.pos);
        }
        a.goalTime = std::min(120.0, a.goalTime + tick);
        if (a.ambition == CitizenGoal::Explore &&
            (a.hunger > 80 || a.inventory.food == 0 ||
             !chunks_.count({a.destination.cx, a.destination.cy}) || a.goalTime > 90))
        {
            a.ambition = CitizenGoal::Return;
            a.goalTime = 0;
            a.hasWaypoint = false;
            SocialEventLog("expedition_aborted", n.id, 0, n.pos);
        }
        if (a.ambition == CitizenGoal::Explore)
        {
            go(a.destination, SocialAction::Explore);
            if (distance(a.destination) < .3)
            {
                // Work at the destination; merely starting a journey grants nothing.
                a.work = std::min(SocietyConfig::WorkSeconds, a.work + tick);
                if (a.work >= SocietyConfig::WorkSeconds)
                {
                    a.work = 0;
                    const int gathered = 3 + int(random() % 4) + a.level / 4;
                    a.materials = std::min(SocietyConfig::MaxStock, a.materials + gathered);
                    a.inventory.food = std::min(SocietyConfig::MaxStock, a.inventory.food + 2);
                    a.expeditions = std::min(1000000, a.expeditions + 1);
                    a.fatigue = std::min(100.0, a.fatigue + 22);
                    GainCitizenExperience(n, 12);
                    SocialEventLog(
                        "expedition_found materials=" + std::to_string(gathered), n.id, 0, n.pos);
                    a.ambition = CitizenGoal::Return;
                    a.goalTime = 0;
                }
            }
            return true;
        }
        // Return, construction, training and healing all happen at the citizen's own village.
        if (!chunks_.count(home))
        {
            // A moving streaming window may hide home. Keep the project and wait safely.
            a.hasGoal = a.hasWaypoint = false;
            SetSocialAction(n, SocialAction::Rest);
            a.goalTime = 0;
            return true;
        }
        if (distance(a.home) >= .3)
        {
            go(a.home, SocialAction::Return);
            if (a.goalTime >= 120)
            {
                finish();
            }
            return true;
        }
        a.hasGoal = a.hasWaypoint = false;
        if (a.materials > 0)
        {
            const int deposit = std::min(a.materials, SocietyConfig::MaxStock - village.materials);
            village.materials += deposit;
            a.materials -= deposit;
            if (deposit > 0)
                SocialEventLog(
                    "village_deposit materials=" + std::to_string(deposit), n.id, 0, n.pos);
        }
        if (a.ambition == CitizenGoal::Return)
        {
            SocialEventLog("expedition_return", n.id, 0, n.pos);
            finish();
        }
        else if (a.ambition == CitizenGoal::Recover)
        {
            SetSocialAction(n, SocialAction::Rest);
            a.fatigue = std::max(0.0, a.fatigue - 2);
            if (a.hunger < SocietyConfig::EatAt)
                a.health = std::min(CitizenMaxHealth(a), a.health + VillageLevel(home));
            if ((a.fatigue <= 10 && a.health >= CitizenMaxHealth(a)) || a.goalTime > 90)
                finish();
        }
        else
        {
            SetSocialAction(
                n, a.ambition == CitizenGoal::Build ? SocialAction::Build : SocialAction::Train);
            a.work = std::min(SocietyConfig::WorkSeconds, a.work + tick);
            if (a.work >= SocietyConfig::WorkSeconds)
            {
                a.work = 0;
                if (a.ambition == CitizenGoal::Build && village.level < 5 && village.materials >= 2)
                {
                    village.materials -= 2;
                    village.construction += 2;
                    GainCitizenExperience(n, 8);
                    SocialEventLog("village_build progress=" + std::to_string(village.construction),
                                   n.id,
                                   0,
                                   n.pos);
                    if (village.construction >= village.level * 12)
                    {
                        village.construction -= village.level * 12;
                        ++village.level;
                        RefreshVillage(home);
                        SocialEventLog("village_level level=" + std::to_string(village.level),
                                       n.id,
                                       0,
                                       a.home);
                    }
                }
                else if (a.ambition == CitizenGoal::Train)
                    GainCitizenExperience(n, 6 + village.level);
                a.fatigue = std::min(100.0, a.fatigue + 12);
                finish();
            }
        }
        return true;
    }
} // namespace ash
