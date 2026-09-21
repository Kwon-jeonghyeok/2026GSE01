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
    void Game::SaveFarming(std::ostream& s) const
    {
        s << farming_.seed << ' ' << farming_.level << ' ' << farming_.xp << ' ' << farming_.shards
          << ' ' << farming_.weapon << ' ' << farming_.harvested << ' ' << farming_.bossSpawned
          << ' ' << farming_.cleared << '\n';
        auto pos = [&](const Position& p)
        {
            s << p.cx << ' ' << p.cy << ' ' << p.x << ' ' << p.y << ' ';
        };
        s << farming_.enemies.size() << '\n';
        for (const auto& eHandle : farming_.enemies)
        {
            const auto& e = *eHandle;

            pos(e.pos);
            s << e.hp << ' ' << e.boss << '\n';
        }
        s << farming_.loot.size() << '\n';
        for (const auto& lHandle : farming_.loot)
        {
            const auto& l = *lHandle;

            pos(l.pos);
            s << int(l.kind) << ' ' << l.amount << '\n';
        }
    }

    bool Game::LoadFarming(std::istream& s)
    {
        FarmingProgress f;
        if (!(s >> f.seed >> f.level >> f.xp >> f.shards >> f.weapon >> f.harvested >>
              f.bossSpawned >> f.cleared) ||
            f.level < 1 || f.level > 30 || f.xp < 0 || f.xp >= 40 + (f.level - 1) * 25 ||
            f.shards < 0 || f.shards > 10000000 || f.weapon < 0 || f.weapon > 10 ||
            f.harvested < 0 || (f.cleared && !f.bossSpawned))
            return false;
        auto pos = [&](Position& p)
        {
            return bool(s >> p.cx >> p.cy >> p.x >> p.y) && p.cx >= -1000000000000LL &&
                   p.cx <= 1000000000000LL && p.cy >= -1000000000000LL && p.cy <= 1000000000000LL &&
                   std::isfinite(p.x) && std::isfinite(p.y) && p.x >= 0 && p.x < 16 && p.y >= 0 &&
                   p.y < 16;
        };
        size_t count = 0;
        if (!(s >> count) || count > 1000000)
            return false;
        int bosses = 0, liveBosses = 0;
        for (size_t i = 0; i < count; ++i)
        {
            EnemyActor e;
            if (!pos(e.pos) || !(s >> e.hp >> e.boss) || e.hp < 0 || e.hp > (e.boss ? 450 : 24))
                return false;
            e.aim = e.pos;
            if (e.boss)
            {
                ++bosses;
                if (e.hp > 0)
                    ++liveBosses;
            }
            f.enemies.push_back(std::make_shared<EnemyActor>(e));
        }
        if (bosses != (f.bossSpawned ? 1 : 0) || (f.cleared && liveBosses != 0) ||
            (f.bossSpawned && !f.cleared && liveBosses != 1))
            return false;
        if (!(s >> count) || count > 1000000)
            return false;
        for (size_t i = 0; i < count; ++i)
        {
            LootActor l;
            int kind;
            if (!pos(l.pos) || !(s >> kind >> l.amount) || kind < 0 || kind > 2 || l.amount < 1 ||
                l.amount > 1000)
                return false;
            l.kind = static_cast<LootKind>(kind);
            f.loot.push_back(std::make_shared<LootActor>(l));
        }
        farming_ = std::move(f);
        return true;
    }
} // namespace ash
