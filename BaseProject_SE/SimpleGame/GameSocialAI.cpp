#include "stdafx.h"
#include "Game.h"
#include "BehaviorTree.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <array>

namespace ash
{
    void NPCActor::Update(Game& game, double dt)
    {
        game.UpdateCitizen(*this, dt);
    }

    void Game::MoveCitizen(NPCActor& n, double dt)
    {
        auto& a = n.social;
        if (!a.hasGoal)
            return;
        if (!a.hasWaypoint)
        {
            // First finish the current cell center, then follow four-connected cells.
            Position center = n.pos;
            center.x = std::floor(center.x) + .5;
            center.y = std::floor(center.y) + .5;
            if (std::hypot(DX(center, n.pos), DY(center, n.pos)) > .01 && ClearShot(n.pos, center))
            {
                a.waypoint = center;
                a.hasWaypoint = true;
            }
            else
            {
                ++socialPaths_;
                constexpr int radius = 12, width = 25, start = radius * width + radius;
                std::array<int, width * width> parent;
                parent.fill(-1);
                parent[start] = start;
                auto cell = [&](int i)
                {
                    Position p = center;
                    p.x += i % width - radius;
                    p.y += i / width - radius;
                    Normalize(p);
                    return p;
                };
                std::queue<int> open;
                open.push(start);
                int best = start;
                double bestDistance = std::hypot(DX(center, a.goal), DY(center, a.goal));
                const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
                while (!open.empty())
                {
                    int current = open.front();
                    open.pop();
                    for (int direction = 0; direction < 4; ++direction)
                    {
                        const int x = current % width + dx[direction],
                                  y = current / width + dy[direction];
                        if (x < 0 || x >= width || y < 0 || y >= width)
                            continue;
                        const int next = y * width + x;
                        if (parent[next] != -1)
                            continue;
                        const auto p = cell(next);
                        if (!chunks_.count({p.cx, p.cy}) || Tile(p) != 0)
                            continue;
                        parent[next] = current;
                        open.push(next);
                        double distance = std::hypot(DX(p, a.goal), DY(p, a.goal));
                        if (distance < bestDistance)
                        {
                            bestDistance = distance;
                            best = next;
                        }
                    }
                }
                if (best == start)
                {
                    a.hasGoal = false;
                    return;
                }
                while (parent[best] != start)
                    best = parent[best];
                a.waypoint = cell(best);
                a.hasWaypoint = true;
            }
        }
        const double x = DX(a.waypoint, n.pos), y = DY(a.waypoint, n.pos),
                     length = std::hypot(x, y);
        const double step = std::min(
            length, dt * SocietyConfig::WalkSpeed * (a.action == SocialAction::Flee ? 1.5 : 1));
        if (length > .000001)
        {
            Position p = n.pos;
            p.x += x / length * step;
            p.y += y / length * step;
            Normalize(p);
            if (ClearShot(n.pos, p))
                n.pos = p;
            else
            {
                a.hasWaypoint = false;
                a.hasGoal = false;
                return;
            }
        }
        if (length <= step + .000001)
            a.hasWaypoint = false;
        if (std::hypot(DX(a.goal, n.pos), DY(a.goal, n.pos)) < .15)
            a.hasGoal = false;
    }

    void Game::UpdateCitizen(NPCActor& n, double dt)
    {
        auto& a = n.social;
        if (diedThisFrame_ || a.health <= 0)
            return;
        if (UpdateCitizenJourney(n, dt) || !chunks_.count({n.pos.cx, n.pos.cy}))
            return;
        if (RestoreWalkablePosition(n.pos))
        {
            a.hasGoal = false;
            a.hasWaypoint = false;
        }
        RestoreWalkablePosition(a.home);
        a.cooldown = std::max(0.0, a.cooldown - dt);
        a.hungerClock += dt;
        while (a.hungerClock >= SocietyConfig::HungerSeconds)
        {
            a.hungerClock -= SocietyConfig::HungerSeconds;
            a.hunger = std::min(100.0, a.hunger + 1);
            if (a.hunger >= 100)
            {
                const int before = a.health;
                a.health = std::max(0, a.health - 1);
                SocialEventLog("starvation hp=" + std::to_string(before) + "->" +
                                   std::to_string(a.health),
                               n.id,
                               n.id,
                               n.pos);
                if (!a.health)
                {
                    // Reuse death cleanup without adding a false attacker relation.
                    a.health = 1;
                    DamageCitizen(n, n.id, 1, "starvation");
                    return;
                }
            }
        }
        a.decision -= dt;
        if (a.decision > 0)
        {
            MoveCitizen(n, dt);
            return;
        }
        a.decision = SocietyConfig::DecisionSeconds;
        ++socialDecisions_;
        auto distance = [&](const Position& p)
        {
            return std::hypot(DX(p, n.pos), DY(p, n.pos));
        };
        auto go = [&](Position p, SocialAction action, std::uint64_t target = 0)
        {
            a.goal = p;
            a.hasGoal = distance(p) > .15;
            a.target = target;
            SetSocialAction(n, action);
        };
        auto stop = [&](SocialAction action)
        {
            a.hasGoal = a.hasWaypoint = false;
            a.target = 0;
            SetSocialAction(n, action);
        };
        auto relation = [](const NPCActor& person, std::uint64_t id)
        {
            auto it = person.social.relations.find(id);
            return it == person.social.relations.end() ? 0 : it->second;
        };
        auto interactable = [&](const NPCActor& other)
        {
            return other.id != n.id && other.social.health > 0 &&
                   chunks_.count({other.pos.cx, other.pos.cy});
        };
        auto combatCitizen = [&](NPCActor& victim)
        {
            go(victim.pos, SocialAction::Fight, victim.id);
            if (distance(victim.pos) <= SocietyConfig::CombatRange && ClearShot(n.pos, victim.pos))
            {
                a.hasGoal = a.hasWaypoint = false;
                if (a.cooldown <= 0)
                {
                    a.cooldown = SocietyConfig::ActionSeconds;
                    DamageCitizen(victim, n.id, CitizenDamage(a));
                }
            }
        };
        // Priority: danger -> hunger -> committed personal/village goal -> occupation.
        BehaviorSelector(
            [&]()
            {
                EnemyActor* enemy = nullptr;
                double nearest = SocietyConfig::DangerRange;
                for (const auto& candidate : farming_.enemies)
                {
                    if (candidate->hp <= 0)
                        continue;
                    const double range = distance(candidate->pos);
                    if (range < nearest)
                    {
                        nearest = range;
                        enemy = candidate.get();
                    }
                }
                const Position* threat = nullptr;
                if (enemy)
                {
                    const bool canDefend = a.role == SocialRole::Guard || nearest <= SocietyConfig::CombatRange;
                    if (canDefend && !enemy->boss &&
                        a.health > CitizenMaxHealth(a) / 3)
                    {
                        go(enemy->pos, SocialAction::Fight, enemy->worldId);
                        if (distance(enemy->pos) <= SocietyConfig::CombatRange &&
                            ClearShot(n.pos, enemy->pos) && a.cooldown <= 0)
                        {
                            a.cooldown = SocietyConfig::ActionSeconds;
                            enemy->hp -= CitizenDamage(a);
                            enemy->hurt = .25;
                            SocialEventLog(
                                "citizen_hit_monster id=" + std::to_string(enemy->worldId) +
                                    " hp=" + std::to_string(enemy->hp + CitizenDamage(a)) +
                                    "->" + std::to_string(std::max(0, enemy->hp)),
                                n.id,
                                0,
                                n.pos);
                            if (enemy->hp <= 0)
                            {
                                GainCitizenExperience(n, 18);
                                Defeat(*enemy, false);
                            }
                            else
                                DamageCitizen(n, enemy->worldId, 3, "monster_retaliation");
                        }
                        return BehaviorStatus::Running;
                    }
                    threat = &enemy->pos;
                }
                if (!threat && a.role == SocialRole::Guard)
                {
                    if (relation(n, 0) <= -20 && distance(player_) < 8)
                    {
                        go(player_, SocialAction::Fight);
                        if (distance(player_) <= SocietyConfig::CombatRange &&
                            ClearShot(n.pos, player_) && a.cooldown <= 0)
                        {
                            a.cooldown = SocietyConfig::ActionSeconds;
                            if (hurtAnim_ <= 0)
                            {
                                const int before = hp_;
                                hp_ -= CitizenDamage(a);
                                hurtAnim_ = .38;
                                SocialEventLog(
                                    "guard_response player_hp=" + std::to_string(before) + "->" +
                                        std::to_string(hp_),
                                    n.id,
                                    0,
                                    n.pos);
                                if (hp_ <= 0)
                                    Die();
                            }
                        }
                        return BehaviorStatus::Running;
                    }
                    for (auto& other : npcs_)
                    {
                        if (!interactable(*other) || distance(other->pos) > 6)
                            continue;
                        bool threat = relation(n, other->id) <= -20;
                        for (const auto& victim : npcs_)
                            if (victim->id != other->id && victim->social.health > 0 &&
                                victim->social.role != SocialRole::Raider &&
                                victim->social.role != SocialRole::Outlaw &&
                                other->social.role != SocialRole::Guard &&
                                distance(victim->pos) < 6 && relation(*victim, other->id) <= -10)
                                threat = true;
                        if (threat)
                        {
                            combatCitizen(*other);
                            return BehaviorStatus::Running;
                        }
                    }
                }
                for (const auto& other : npcs_)
                    if (!threat && interactable(*other) && relation(n, other->id) < 0 &&
                        distance(other->pos) < SocietyConfig::DangerRange &&
                        (other->social.role == SocialRole::Raider ||
                         other->social.role == SocialRole::Outlaw ||
                         other->social.role == SocialRole::Opportunist))
                    {
                        threat = &other->pos;
                        break;
                    }
                if (!threat)
                    return BehaviorStatus::Failure;
                Position escape = n.pos;
                double x = DX(n.pos, *threat), y = DY(n.pos, *threat), len = std::hypot(x, y);
                if (len < .01)
                {
                    x = 1;
                    y = 0;
                    len = 1;
                }
                escape.x += x / len * 4;
                escape.y += y / len * 4;
                Normalize(escape);
                go(escape, SocialAction::Flee);
                return BehaviorStatus::Running;
            },
            [&]()
            {
                return BehaviorSelector(
                    [&]()
                    {
                        if (a.hunger < SocietyConfig::EatAt)
                            return BehaviorStatus::Failure;
                        if (a.inventory.food > 0)
                        {
                            --a.inventory.food;
                            const double before = a.hunger;
                            a.hunger = std::max(0.0, a.hunger - SocietyConfig::EatRecovery);
                            stop(SocialAction::Eat);
                            SocialEventLog("consume food=" + std::to_string(a.inventory.food + 1) +
                                               "->" + std::to_string(a.inventory.food) +
                                               " hunger=" + std::to_string(before) + "->" +
                                               std::to_string(a.hunger),
                                           n.id,
                                           n.id,
                                           n.pos);
                            return BehaviorStatus::Running;
                        }
                        NPCActor* seller = nullptr;
                        for (const auto& other : npcs_)
                            if (interactable(*other) && other->social.inventory.food > 1 &&
                                relation(*other, n.id) > -20 && relation(n, other->id) > -20 &&
                                (!seller || distance(other->pos) < distance(seller->pos)))
                                seller = other.get();
                        if (seller && a.inventory.coins > 0)
                        {
                            go(seller->pos, SocialAction::Trade, seller->id);
                            if (a.cooldown <= 0 && TradeFood(&n, seller))
                            {
                                a.cooldown = SocietyConfig::ActionSeconds;
                                a.hasGoal = a.hasWaypoint = false;
                            }
                            return BehaviorStatus::Running;
                        }
                        return BehaviorStatus::Failure;
                    },
                    [&]()
                    {
                        if (PursueCitizenGoal(n))
                            return BehaviorStatus::Running;
                        if (a.role == SocialRole::Producer)
                        {
                            if (distance(a.home) >= .2)
                                go(a.home, SocialAction::Walk);
                            if (distance(a.home) < .2)
                            {
                                stop(SocialAction::Work);
                                a.work = std::min(SocietyConfig::WorkSeconds,
                                                  a.work + SocietyConfig::DecisionSeconds);
                                if (a.work >= SocietyConfig::WorkSeconds &&
                                    a.inventory.food < SocietyConfig::MaxStock)
                                {
                                    a.work = 0;
                                    const int beforeFood = a.inventory.food;
                                    a.inventory.food = std::min(
                                        SocietyConfig::MaxStock,
                                        a.inventory.food + 1 +
                                            (VillageLevel({a.home.cx, a.home.cy}) - 1) / 2 +
                                            a.level / 5);
                                    GainCitizenExperience(n, 2);
                                    a.fatigue = std::min(100.0, a.fatigue + 2);
                                    SocialEventLog("produce food=" + std::to_string(beforeFood) +
                                                       "->" + std::to_string(a.inventory.food),
                                                   n.id,
                                                   0,
                                                   n.pos);
                                }
                            }
                        }
                        else if (a.role == SocialRole::Merchant)
                        {
                            NPCActor* partner = nullptr;
                            const bool buying = a.inventory.food < 6;
                            for (auto& other : npcs_)
                            {
                                if (!interactable(*other) || relation(n, other->id) <= -20 ||
                                    relation(*other, n.id) <= -20)
                                    continue;
                                bool eligible = buying
                                                    ? (other->social.role == SocialRole::Producer &&
                                                       other->social.inventory.food > 5 &&
                                                       a.inventory.coins > 0)
                                                    : (other->social.inventory.food < 5 &&
                                                       other->social.inventory.coins > 0);
                                if (eligible &&
                                    (!partner || distance(other->pos) < distance(partner->pos)))
                                    partner = other.get();
                            }
                            if (partner)
                            {
                                go(partner->pos, SocialAction::Trade, partner->id);
                                if (a.cooldown <= 0 &&
                                    TradeFood(buying ? &n : partner, buying ? partner : &n))
                                {
                                    a.cooldown = SocietyConfig::ActionSeconds;
                                    a.hasGoal = a.hasWaypoint = false;
                                }
                            }
                            else
                                stop(SocialAction::Rest);
                        }
                        else if (a.role == SocialRole::Raider || a.role == SocialRole::Outlaw ||
                                 a.role == SocialRole::Opportunist)
                        {
                            NPCActor* victim = nullptr;
                            for (auto& other : npcs_)
                                if (interactable(*other) && other->social.inventory.food > 0 &&
                                    other->social.role != SocialRole::Raider &&
                                    other->social.role != SocialRole::Outlaw &&
                                    (a.role != SocialRole::Opportunist ||
                                     relation(n, other->id) <= 0 || a.inventory.coins > 0) &&
                                    (!victim || distance(other->pos) < distance(victim->pos)))
                                    victim = other.get();
                            if (victim)
                            {
                                go(victim->pos,
                                   a.role == SocialRole::Outlaw ? SocialAction::Fight
                                                                : SocialAction::Trade,
                                   victim->id);
                                if (distance(victim->pos) <= SocietyConfig::CombatRange &&
                                    ClearShot(n.pos, victim->pos) && a.cooldown <= 0)
                                {
                                    a.cooldown = SocietyConfig::ActionSeconds;
                                    if (a.role == SocialRole::Opportunist &&
                                        relation(n, victim->id) >= 0 &&
                                        relation(*victim, n.id) > -20 && a.inventory.coins > 0)
                                        TradeFood(&n, victim);
                                    else if (a.role == SocialRole::Outlaw)
                                    {
                                        SetSocialAction(n, SocialAction::Fight);
                                        DamageCitizen(*victim, n.id, CitizenDamage(a));
                                    }
                                    else if (a.inventory.food < SocietyConfig::MaxStock)
                                    {
                                        --victim->social.inventory.food;
                                        ++a.inventory.food;
                                        SocialEventLog(
                                            "raid thief_food=" +
                                                std::to_string(a.inventory.food - 1) + "->" +
                                                std::to_string(a.inventory.food) + " victim_food=" +
                                                std::to_string(victim->social.inventory.food + 1) +
                                                "->" +
                                                std::to_string(victim->social.inventory.food),
                                            n.id,
                                            victim->id,
                                            n.pos);
                                        ChangeRelation(*victim, n.id, SocietyConfig::LootRelation);
                                    }
                                }
                            }
                            else
                                go(a.home, SocialAction::Walk);
                        }
                        else if (!a.hasGoal)
                        {
                            society_.random ^= society_.random << 13;
                            society_.random ^= society_.random >> 7;
                            society_.random ^= society_.random << 17;
                            Position goal = a.home;
                            goal.x += int(society_.random % 9) - 4;
                            goal.y += int((society_.random >> 8) % 9) - 4;
                            Normalize(goal);
                            go(goal, SocialAction::Walk);
                        }
                        return BehaviorStatus::Running;
                    });
            });
        if (!diedThisFrame_ && a.health > 0)
            MoveCitizen(n, dt);
    }
} // namespace ash
