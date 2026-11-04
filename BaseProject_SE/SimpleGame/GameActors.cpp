#include "stdafx.h"
#include "Game.h"
#include "GameActors.h"
#include "GameUI.h"
#include "BehaviorTree.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>
#include <iomanip>

namespace ash
{
    void PlayerActor::Update(Game& game, double dt)
    {
        game.UpdatePlayer(dt);
        pos = game.player_;
    }

    void PlayerActor::Draw(Game& game, Renderer& r, const Position& world) const
    {
        if (!game.DrawPlayerArt(r, world))
            game.Person(r, game.Project(world, r), Color(.63f, .40f, .23f), true);
    }

    void Game::UpdatePlayer(double dt)
    {
        dashCooldown_ = std::max(0.0, dashCooldown_-dt);
        dashTime_ = std::max(0.0, dashTime_-dt);
        if (keys_['r'] && farming_.upgrades[1]>0 && dashCooldown_<=0 && (keys_['w'] || keys_['a'] || keys_['s'] || keys_['d']))
        {
            dashTime_ = .18;
            dashCooldown_ = 5-farming_.upgrades[1]*.8;
        }
        const Position before = player_;
        if (!dialogOpen_ && !journal_)
        {
            attackFlash_ = std::max(0.0, attackFlash_ - dt);
            // Inverse isometric axes: W moves up the screen, D moves right.
            double sx = double(keys_['d']) - double(keys_['a']),
                   sy = double(keys_['s']) - double(keys_['w']);
            double vx = (sx + sy) * .70710678, vy = (sy - sx) * .70710678, len = std::hypot(vx, vy);
            if (len > 0 && hurtAnim_ <= .15 && interactAnim_ <= 0)
            {
                vx /= len;
                vy /= len;
                Position p = player_;
                p.x += vx * dt * SocietyConfig::PlayerSpeed * (1+farming_.upgrades[4]*.08) * (dashTime_>0 ? 2.5 : 1);
                Normalize(p);
                if (std::abs(p.cx) < 1000000000000LL && Tile(p) == 0 && ClearShot(player_, p))
                    player_ = p;
                p = player_;
                p.y += vy * dt * SocietyConfig::PlayerSpeed * (1+farming_.upgrades[4]*.08) * (dashTime_>0 ? 2.5 : 1);
                Normalize(p);
                if (std::abs(p.cy) < 1000000000000LL && Tile(p) == 0 && ClearShot(player_, p))
                    player_ = p;
                Stream();
            }
        }
        const double moved = std::hypot(DX(player_, before), DY(player_, before));
        const bool walking = moved > .00001 && moved < 1.0;
        if (walking)
        {
            walkPhase_ += moved * 8.0;
            FaceToward(Position{before.cx,
                                before.cy,
                                before.x + 2 * DX(player_, before),
                                before.y + 2 * DY(player_, before)});
        }
        const double desired = walking ? 1.0 : 0.0;
        walkBlend_ += (desired - walkBlend_) * std::min(1.0, dt * 16.0);
    }

    void ProjectileActor::Update(Game& game, double dt)
    {
        if (game.diedThisFrame_ || game.farming_.pendingUpgrades > 0)
            return;
        auto& shot = *this;
        double travel = std::min(12 * dt, shot.remaining);
        int steps = std::max(1, int(std::ceil(travel / .15)));
        for (int step = 0; step < steps && shot.remaining > 0; ++step)
        {
            shot.pos.x += shot.vx / 12 * travel / steps;
            shot.pos.y += shot.vy / 12 * travel / steps;
            game.Normalize(shot.pos);
            shot.remaining -= travel / steps;
            if (game.Tile(shot.pos) != 0)
            {
                shot.remaining = 0;
                break;
            }
            if (shot.manual)
                for (auto& npc : game.npcs_)
                {
                    if (npc->social.health <= 0 || !game.scene_.IsActive(npc->Id()))
                        continue;
                    if (std::hypot(game.DX(npc->pos, shot.pos), game.DY(npc->pos, shot.pos)) < .48)
                    {
                        shot.remaining = 0;
                        game.AttackCitizen(*npc, shot.damage);
                        break;
                    }
                }
            if (shot.remaining <= 0)
                break;
            for (auto& enemy : game.farming_.enemies)
            {
                auto& e = *enemy;
                if (e.hp <= 0 || !game.scene_.IsActive(e.Id()))
                    continue;
                if (std::hypot(game.DX(e.pos, shot.pos), game.DY(e.pos, shot.pos)) <
                    (e.boss ? .85 : .48))
                {
                    e.hp -= shot.damage;
                    e.hurt = .25;
                    if (!e.boss)
                    {
                        e.attack = 0;
                        e.pending = false;
                        e.cooldown = .3;
                    }
                    shot.remaining = 0;
                    if (e.hp <= 0)
                        game.Defeat(e);
                    break;
                }
            }
        }
    }

    void EnemyActor::Update(Game& game, double dt)
    {
        if (game.farming_.pendingUpgrades > 0) return;
        if (game.diedThisFrame_ || game.farming_.pendingUpgrades > 0)
            return;
        if (game.RestoreWalkablePosition(pos))
            hasNavigationTarget = false;
        if (boss)
        {
            UpdateBoss(game, dt);
            return;
        }
        auto& e = *this;
        const int radius = 12, width = 25, center = radius * width + radius;
        const int* distance = game.flowDistance_.data();
        const int nx[] = {1, -1, 0, 0}, ny[] = {0, 0, 1, -1};
        auto cellPos = [&](int x, int y)
        {
            Position p = game.player_;
            p.x = std::floor(p.x) + x - radius + .5;
            p.y = std::floor(p.y) + y - radius + .5;
            game.Normalize(p);
            return p;
        };

        if (e.hp <= 0 || (!e.boss && std::hypot(game.DX(e.pos, game.player_),
                                                game.DY(e.pos, game.player_)) > 12))
            return;
        e.hurt = std::max(0.0, e.hurt - dt);
        e.cooldown = std::max(0.0, e.cooldown - dt);
        double d = std::hypot(game.DX(e.pos, game.player_), game.DY(e.pos, game.player_));
        if (e.attack > 0)
        {
            e.attack = std::max(0.0, e.attack - dt);
            const double hitTime = e.boss ? .45 : .5;
            if (e.pending && e.attack <= hitTime)
            {
                e.pending = false;
                bool hit = e.boss ? std::hypot(game.DX(e.aim, game.player_),
                                               game.DY(e.aim, game.player_)) < 2.6
                                  : d < 1.4;
                if (hit && game.hurtAnim_ <= 0)
                {
                    game.hp_ -= (e.boss ? 28 : 9) + int(std::min(12.0, game.farming_.combatTime/90));
                    game.hurtAnim_ = .38;
                    game.interactAnim_ = 0;
                    if (game.hp_ <= 0)
                    {
                        game.Die();
                        return;
                    }
                }
            }
            return;
        }
        if (d < (e.boss ? 5.0 : 1.25) && e.cooldown <= 0)
        {
            e.attack = e.boss ? 1.45 : .75;
            e.cooldown = e.boss ? 2.0 : 1.1;
            e.pending = true;
            e.aim = game.player_;
            double face = game.DX(game.player_, e.pos) - game.DY(game.player_, e.pos);
            if (std::abs(face) > .05)
                e.facing = face < 0 ? -1.f : 1.f;
            return;
        }
        if (d > 1.1 && e.hurt <= 0)
        {
            int x = int(std::floor(game.DX(e.pos, game.player_) + game.player_.x -
                                   std::floor(game.player_.x))) +
                    radius;
            int y = int(std::floor(game.DY(e.pos, game.player_) + game.player_.y -
                                   std::floor(game.player_.y))) +
                    radius;
            if (x < 1 || y < 1 || x >= width - 1 || y >= width - 1)
                return;
            int current = y * width + x, best = current;
            for (int i = 0; i < 4; ++i)
            {
                int c = (y + ny[i]) * width + x + nx[i];
                if (distance[c] >= 0 && (distance[best] < 0 || distance[c] < distance[best]))
                    best = c;
            }
            Position target = best == center ? game.player_ : cellPos(best % width, best / width);
            double dx = game.DX(target, e.pos), dy = game.DY(target, e.pos),
                   len = std::hypot(dx, dy);
            if (len > .01)
            {
                double speed = e.boss ? 1.0 : 1.5;
                Position p = e.pos;
                p.x += dx / len * std::min(len, speed * dt);
                p.y += dy / len * std::min(len, speed * dt);
                game.Normalize(p);
                if (game.Tile(p) == 0)
                    e.pos = p;
            }
        }
    }

    void EnemyActor::UpdateBoss(Game& game, double dt)
    {
        if (hp <= 0)
            return;
        hurt = std::max(0.0, hurt - dt);
        cooldown = std::max(0.0, cooldown - dt);
        const double distance = std::hypot(game.DX(pos, game.player_), game.DY(pos, game.player_));
        constexpr double attackRange = 5.0;

        // Finish a committed attack, including recovery, before checking chase range.
        // Selector: Sequence(attacking or in range, attack or wait), otherwise chase.
        BehaviorSelector(
            [&]()
            {
                return BehaviorSequence(
                    [&]()
                    {
                        return attack > 0 || distance <= attackRange ? BehaviorStatus::Success
                                                                     : BehaviorStatus::Failure;
                    },
                    [&]()
                    {
                        hasNavigationTarget = false;
                        if (attack > 0)
                        {
                            attack = std::max(0.0, attack - dt);
                            if (pending && attack <= .45)
                            {
                                pending = false;
                                if (std::hypot(game.DX(aim, game.player_),
                                               game.DY(aim, game.player_)) < 2.6 &&
                                    game.hurtAnim_ <= 0)
                                {
                                    game.hp_ -= 28;
                                    game.hurtAnim_ = .38;
                                    game.interactAnim_ = 0;
                                    if (game.hp_ <= 0)
                                        game.Die();
                                }
                            }
                        }
                        else if (cooldown <= 0)
                        {
                            attack = 1.45;
                            cooldown = 2.0;
                            pending = true;
                            aim = game.player_;
                            const double face =
                                game.DX(game.player_, pos) - game.DY(game.player_, pos);
                            if (std::abs(face) > .05)
                                facing = face < 0 ? -1.f : 1.f;
                        }
                        return BehaviorStatus::Running;
                    });
            },
            [&]()
            {
                // This branch runs only after the previous attack has fully completed.
                game.PursueBoss(*this, dt);
                return BehaviorStatus::Running;
            });
    }

    void LootActor::Update(Game& game, double dt)
    {
        if (game.farming_.pendingUpgrades > 0) return;
        if (game.diedThisFrame_ || game.farming_.pendingUpgrades > 0)
            return;
        auto& item = *this;
        const double pickupRadius = 2.5;
        if (item.amount <= 0)
            return;
        double d = std::hypot(game.DX(item.pos, game.player_), game.DY(item.pos, game.player_));
        if (d < pickupRadius)
        {
            if (d < .35)
            {
                if (item.kind == LootKind::Soul)
                    game.GainXP(item.amount);
                else if (item.kind == LootKind::Shard)
                    game.farming_.shards += item.amount;
                else
                    game.hp_ = std::min(game.MaxHealth(), game.hp_ + item.amount);
                item.amount = 0;
                ++game.farming_.harvested;
            }
            else
            {
                double speed = std::min(d, dt * (5 + 5 / (d + .5)));
                item.pos.x += game.DX(game.player_, item.pos) / d * speed;
                item.pos.y += game.DY(game.player_, item.pos) / d * speed;
                game.Normalize(item.pos);
            }
        }
    }

    void NPCActor::Draw(Game& game, Renderer& r, const Position& world) const
    {
        Point q = game.Project(world, r);
        const bool hostile = social.role == SocialRole::Raider || social.role == SocialRole::Outlaw;
        if (!game.DrawCitizenArt(r, *this, world))
            game.Person(r,
                        q,
                        hostile                            ? Color(.55f, .27f, .25f)
                        : social.role == SocialRole::Guard ? Color(.38f, .45f, .65f)
                                                           : Color(.32f, .43f, .47f),
                        false);
        ui::Center(r,
                   q.x,
                   q.y - 76,
                   std::string(RoleName(social.role)) + " · " + ActionName(social.action),
                   Color(.7f, .8f, .7f));
        ui::Center(r,
                   q.x,
                   q.y - 54,
                   (social.native ? "주민 " : "잔향 ") + std::to_string(id) + " · " +
                       std::to_string(social.level) + "레벨",
                   ui::Gold());
    }

    void EnemyActor::Draw(Game& game, Renderer& r, const Position& world) const
    {
        EnemyActor pose = *this;
        pose.pos = world;
        game.DrawFarmingEnemy(r, pose);
    }

    void ProjectileActor::Draw(Game& game, Renderer& r, const Position& world) const
    {
        Point q = game.Project(world, r, 22);
        r.Ellipse(q.x, q.y, 4, 3, Color(2.5f, 1.5f, .6f));
    }

    void LootActor::Draw(Game& game, Renderer& r, const Position& world) const
    {
        Point q = game.Project(world, r);
        Color c = kind == LootKind::Soul
                      ? Color(.3f, .7f, 1.5f)
                      : (kind == LootKind::Shard ? Color(.85f, .7f, .4f) : Color(.4f, 1.1f, .5f));
        float y = q.y - 5 + float(std::sin(game.time_ * 4)) * 2;
        r.Polygon({{q.x, y - 5}, {q.x + 4, y}, {q.x, y + 5}, {q.x - 4, y}}, c);
    }

    void HUDActor::Draw(Game& game, Renderer& r, const Position&) const
    {
        game.DrawHUD(r);
    }

} // namespace ash
