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
            message_ =
                "레벨이 올랐습니다! 공격력, 공격 속도, 최대 생명과 습득 범위가 증가했습니다.";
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
            message_ = "지팡이를 더 이상 강화할 수 없습니다.";
            return;
        }
        const auto altar = Landmark({player_.cx, player_.cy});
        if (std::hypot(DX(altar, player_), DY(altar, player_)) > 2.5)
        {
            message_ = "빛나는 제단에 다가가 [U]를 눌러 지팡이를 강화하세요.";
            return;
        }
        int cost = 4 + farming_.weapon * 3;
        if (farming_.shards < cost)
        {
            message_ = "필요한 강화 조각: " + std::to_string(cost) +
                       "개. 그림자를 처치하고 전리품을 모으세요.";
            return;
        }
        farming_.shards -= cost;
        ++farming_.weapon;
        interactAnim_ = .8;
        FaceToward(altar);
        message_ = "지팡이를 강화했습니다. 공격력이 오르고 발사 대기 시간이 줄었습니다.";
        Save();
    }

    void Game::FireProjectile(bool manual)
    {
        if (playerActor_ && !scene_.IsActive(playerActor_->Id()))
            return;
        if (shotCooldown_ > 0 || interactAnim_ > 0 || hurtAnim_ > 0 || dialogOpen_ || journal_)
            return;
        const Position* target = nullptr;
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
                target = &e.pos;
            }
        }
        if (manual)
            for (const auto& npc : npcs_)
            {
                if (npc->social.health <= 0 || !chunks_.count({npc->pos.cx, npc->pos.cy}) ||
                    (npc->Id() && !scene_.IsActive(npc->Id())))
                    continue;
                const double distance = std::hypot(DX(npc->pos, player_), DY(npc->pos, player_));
                if (distance < nearest && ClearShot(player_, npc->pos))
                {
                    nearest = distance;
                    target = &npc->pos;
                }
            }
        if (!target || nearest < .001)
            return;
        FaceToward(*target);
        ProjectileActor shot;
        shot.pos = player_;
        shot.vx = DX(*target, player_) / nearest * 12;
        shot.vy = DY(*target, player_) / nearest * 12;
        shot.damage = ProjectileDamage();
        shot.manual = manual;
        projectiles_.push_back(std::make_shared<ProjectileActor>(shot));
        shotCooldown_ = FireCooldown();
        attackFlash_ = .42;
        attackPending_ = false;
    }

    void Game::Defeat(EnemyActor& e, bool playerCredit)
    {
        if (e.defeatRecorded)
            return;
        e.defeatRecorded = true;
        e.hp = 0;
        if (!playerCredit)
            return;
        EvaluateLife("kill", e.worldId, e.pos);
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
            message_ = "공허의 파수꾼을 쓰러뜨렸습니다. 보상을 거두고 새로운 땅으로 향하세요.";
        }
    }
} // namespace ash
