#include "stdafx.h"
#include "Game.h"
#include "GameActors.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>
#include <iomanip>

namespace ash
{
    int Game::MaxHealth() const
    {
        return 100 + (farming_.level - 1) * 12;
    }

    int Game::ProjectileDamage() const
    {
        return 10 + (farming_.level - 1) * 3 + farming_.weapon * 5;
    }

    int Game::NextXP() const
    {
        return 40 + (farming_.level - 1) * 25;
    }

    double Game::FireCooldown() const
    {
        return std::max(.22, .85 - (farming_.level - 1) * .045 - farming_.weapon * .035);
    }

    void Game::GainXP(int amount)
    {
        if (farming_.level >= 30)
            return;
        farming_.xp += amount;
        while (farming_.level < 30 && farming_.xp >= NextXP())
        {
            farming_.xp -= NextXP();
            ++farming_.level;
            hp_ = std::min(MaxHealth(), hp_ + 12);
            levelFlash_ = 1.4;
            message_ = "Level up! Damage, fire rate, max health and pickup reach improved.";
        }
        if (farming_.level == 30)
            farming_.xp = 0;
    }

    void Game::UpgradeWeapon()
    {
        if (dialogOpen_ || journal_ || hurtAnim_ > 0)
            return;
        if (farming_.weapon >= 10)
        {
            message_ = "Ember wand is fully upgraded.";
            return;
        }
        const auto altar = Landmark({player_.cx, player_.cy});
        if (std::hypot(DX(altar, player_), DY(altar, player_)) > 2.5)
        {
            message_ = "Find an amber altar, then press U to forge your wand.";
            return;
        }
        int cost = 4 + farming_.weapon * 3;
        if (farming_.shards < cost)
        {
            message_ = "Need " + std::to_string(cost) +
                       " iron shards. Defeat shades and collect their drops.";
            return;
        }
        farming_.shards -= cost;
        ++farming_.weapon;
        interactAnim_ = .8;
        FaceToward(altar);
        message_ = "Wand upgraded: more damage and a shorter projectile cooldown.";
        Save();
    }

    void Game::FireProjectile()
    {
        if (playerActor_ && !scene_.IsActive(playerActor_->Id()))
            return;
        if (shotCooldown_ > 0 || interactAnim_ > 0 || hurtAnim_ > 0 || dialogOpen_ || journal_)
            return;
        const EnemyActor* target = nullptr;
        double nearest = 8.0;
        for (const auto& eHandle : farming_.enemies)
        {
            const auto& e = *eHandle;

            if (e.hp <= 0 || (e.Id() && !scene_.IsActive(e.Id())))
                continue;
            double d = std::hypot(DX(e.pos, player_), DY(e.pos, player_));
            if (d < nearest && ClearShot(player_, e.pos))
            {
                nearest = d;
                target = &e;
            }
        }
        if (!target || nearest < .001)
            return;
        FaceToward(target->pos);
        ProjectileActor shot;
        shot.pos = player_;
        shot.vx = DX(target->pos, player_) / nearest * 12;
        shot.vy = DY(target->pos, player_) / nearest * 12;
        shot.damage = ProjectileDamage();
        projectiles_.push_back(std::make_shared<ProjectileActor>(shot));
        shotCooldown_ = FireCooldown();
        attackFlash_ = .42;
        attackPending_ = false;
    }

    void Game::Defeat(EnemyActor& e)
    {
        e.hp = 0;
        ++kills_;
        if (traits_.courage < 1000000)
            ++traits_.courage;
        GainXP(e.boss ? 150 : 12);
        auto drop = [&](LootKind kind, int amount, double offset)
        {
            LootActor item;
            item.pos = e.pos;
            Position offsetPos = e.pos;
            offsetPos.x += offset;
            Normalize(offsetPos);
            if (Tile(offsetPos) == 0)
                item.pos = offsetPos;
            item.kind = kind;
            item.amount = amount;
            farming_.loot.push_back(std::make_shared<LootActor>(item));
        };
        drop(LootKind::Soul, e.boss ? 200 : 18, 0);
        drop(LootKind::Shard, e.boss ? 12 : 1, .25);
        if (e.boss || kills_ % 3 == 0)
            drop(LootKind::Health, e.boss ? 60 : 25, -.25);
        if (e.boss)
        {
            farming_.cleared = true;
            message_ = "LEVEL 1 COMPLETE - The Hollow Warden falls. Collect your rewards and keep "
                       "exploring.";
        }
    }
} // namespace ash
