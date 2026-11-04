#include "stdafx.h"
#include "Game.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>
#include <iomanip>

namespace ash
{

    void Game::SpawnRegion(Key key)
    {
        const auto it = chunks_.find(key);
        if (it == chunks_.end())
            return;
        int spawned = 0;
        for (int i = 0; i < Side * Side && spawned < 9; ++i)
        {
            int cell = int((Hash(key.first, key.second) ^ farming_.seed) + i * 73) % 256;
            // Unsigned arithmetic above can narrow to a negative signed integer.
            if (cell < 0)
                cell += 256;
            Position p;
            p.cx = key.first;
            p.cy = key.second;
            p.x = cell % Side + .5;
            p.y = cell / Side + .5;
            if (IsVillage(key))
                continue;
            if (it->second.tiles[cell] != 0 || std::hypot(DX(p, player_), DY(p, player_)) < 4.5)
                continue;
            EnemyActor e;
            e.worldId = (std::uint64_t(1) << 63) | society_.nextMonster++;
            e.hp = 24 + int(std::min(120.0, farming_.combatTime/12));
            e.pos = p;
            e.aim = p;
            farming_.enemies.push_back(std::make_shared<EnemyActor>(e));
            ++spawned;
        }
    }

    void Game::UpdateFarming(double dt)
    {
        farming_.combatTime += dt;
        if ((spawnTimer_ += dt) >= 12)
        {
            spawnTimer_ = 0;
            int living = 0;
            for (const auto& enemy : farming_.enemies)
                if (enemy->hp>0 && std::hypot(DX(enemy->pos,player_),DY(enemy->pos,player_))<32) ++living;
            if (living<45) SpawnRegion({player_.cx,player_.cy});
        }
        shotCooldown_ = std::max(0.0, shotCooldown_ - dt);
        levelFlash_ = std::max(0.0, levelFlash_ - dt);
        if (keys_[' '])
            FireProjectile(true);
        else if (autoFire_)
            FireProjectile();
        SyncScene();
        scene_.Update(*this, ActorPhase::ProjectileActor, dt);
        if (farming_.pendingUpgrades>0) return;
        SyncScene();
        BuildFlowField();
        scene_.Update(*this, ActorPhase::Enemy, dt);
        if (diedThisFrame_)
            return;
        scene_.Update(*this, ActorPhase::LootActor, dt);
        SyncScene();
        if (!farming_.bossSpawned && farming_.level >= 10 && farming_.combatTime >= 300)
        {
            EnemyActor boss;
            boss.worldId = (std::uint64_t(1) << 63) | society_.nextMonster++;
            boss.boss = true;
            boss.hp = 450;
            boss.pos.cx = 0;
            boss.pos.x = 8;
            boss.pos.y = 8;
            boss.aim = boss.pos;
            farming_.enemies.push_back(std::make_shared<EnemyActor>(boss));
            farming_.bossSpawned = true;
            message_ = "중앙 지역 (0, 0)에서 공허의 파수꾼이 깨어났습니다. 당신을 쫓아옵니다!";
            Save();
        }
    }
} // namespace ash
