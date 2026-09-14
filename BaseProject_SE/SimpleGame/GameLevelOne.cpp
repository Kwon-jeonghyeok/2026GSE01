#include "stdafx.h"
#include "Game.h"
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

    void Game::RepairConnectivity(Chunk& chunk)
    {
        // The two-tile cross joins every chunk edge. Flood-fill discards isolated floor pockets.
        bool reached[Side * Side] = {};
        std::queue<int> pending;
        pending.push(8 * Side + 8);
        reached[8 * Side + 8] = true;
        const int dx[] = {1, -1, 0, 0};
        const int dy[] = {0, 0, 1, -1};
        while (!pending.empty())
        {
            int cell = pending.front();
            pending.pop();
            for (int i = 0; i < 4; ++i)
            {
                int x = cell % Side + dx[i], y = cell / Side + dy[i];
                if (x < 0 || y < 0 || x >= Side || y >= Side)
                    continue;
                int next = y * Side + x;
                if (!reached[next] && chunk.tiles[next] == 0)
                {
                    reached[next] = true;
                    pending.push(next);
                }
            }
        }
        for (int i = 0; i < Side * Side; ++i)
        {
            if (chunk.tiles[i] == 0 && !reached[i])
                chunk.tiles[i] = 1;
        }
    }

    void Game::SpawnRegion(Key key)
    {
        const auto it = chunks_.find(key);
        if (it == chunks_.end())
            return;
        int spawned = 0;
        for (int i = 0; i < Side * Side && spawned < 6; ++i)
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
            if (it->second.tiles[cell] != 0 || std::hypot(DX(p, player_), DY(p, player_)) < 4.5)
                continue;
            FarmingEnemy e;
            e.pos = p;
            e.aim = p;
            farming_.enemies.push_back(e);
            ++spawned;
        }
    }

    bool Game::ClearShot(const Position& from, const Position& to) const
    {
        const double x = DX(to, from), y = DY(to, from), distance = std::hypot(x, y);
        const int steps = std::max(1, int(std::ceil(distance / .18)));
        for (int i = 1; i <= steps; ++i)
        {
            Position p = from;
            p.x += x * i / steps;
            p.y += y * i / steps;
            Normalize(p);
            if (!chunks_.count({p.cx, p.cy}) || Tile(p) != 0)
                return false;
        }
        return true;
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
        if (shotCooldown_ > 0 || interactAnim_ > 0 || hurtAnim_ > 0 || dialogOpen_ || journal_)
            return;
        const FarmingEnemy* target = nullptr;
        double nearest = 8.0;
        for (const auto& e : farming_.enemies)
        {
            if (e.hp <= 0)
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
        Projectile shot;
        shot.pos = player_;
        shot.vx = DX(target->pos, player_) / nearest * 12;
        shot.vy = DY(target->pos, player_) / nearest * 12;
        shot.damage = ProjectileDamage();
        projectiles_.push_back(shot);
        shotCooldown_ = FireCooldown();
        attackFlash_ = .42;
        attackPending_ = false;
    }

    void Game::Defeat(FarmingEnemy& e)
    {
        e.hp = 0;
        ++kills_;
        if (traits_.courage < 1000000)
            ++traits_.courage;
        GainXP(e.boss ? 150 : 12);
        auto drop = [&](LootKind kind, int amount, double offset)
        {
            Loot item;
            item.pos = e.pos;
            Position offsetPos = e.pos;
            offsetPos.x += offset;
            Normalize(offsetPos);
            if (Tile(offsetPos) == 0)
                item.pos = offsetPos;
            item.kind = kind;
            item.amount = amount;
            farming_.loot.push_back(item);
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

    void Game::UpdateFarming(double dt)
    {
        shotCooldown_ = std::max(0.0, shotCooldown_ - dt);
        levelFlash_ = std::max(0.0, levelFlash_ - dt);
        if (autoFire_)
            FireProjectile();
        // Fixed small projectile substeps prevent skipping enemies or thin obstacles.
        for (auto& shot : projectiles_)
        {
            double travel = std::min(12 * dt, shot.remaining);
            int steps = std::max(1, int(std::ceil(travel / .15)));
            for (int step = 0; step < steps && shot.remaining > 0; ++step)
            {
                shot.pos.x += shot.vx / 12 * travel / steps;
                shot.pos.y += shot.vy / 12 * travel / steps;
                Normalize(shot.pos);
                shot.remaining -= travel / steps;
                if (Tile(shot.pos) != 0)
                {
                    shot.remaining = 0;
                    break;
                }
                for (auto& e : farming_.enemies)
                {
                    if (e.hp <= 0)
                        continue;
                    if (std::hypot(DX(e.pos, shot.pos), DY(e.pos, shot.pos)) < (e.boss ? .85 : .48))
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
                            Defeat(e);
                        break;
                    }
                }
            }
        }
        projectiles_.erase(std::remove_if(projectiles_.begin(),
                                          projectiles_.end(),
                                          [](const Projectile& p)
                                          {
                                              return p.remaining <= .0001;
                                          }),
                           projectiles_.end());

        // Local flow field: every pursuing enemy follows traversable cells, not a straight line
        // through trees.
        const int radius = 12, width = radius * 2 + 1;
        int distance[width * width];
        std::fill(distance, distance + width * width, -1);
        auto cellPos = [&](int x, int y)
        {
            Position p = player_;
            p.x = std::floor(p.x) + x - radius + .5;
            p.y = std::floor(p.y) + y - radius + .5;
            Normalize(p);
            return p;
        };
        std::queue<int> open;
        int center = radius * width + radius;
        distance[center] = 0;
        open.push(center);
        const int nx[] = {1, -1, 0, 0}, ny[] = {0, 0, 1, -1};
        while (!open.empty())
        {
            int c = open.front();
            open.pop();
            for (int i = 0; i < 4; ++i)
            {
                int x = c % width + nx[i], y = c / width + ny[i];
                if (x < 0 || y < 0 || x >= width || y >= width)
                    continue;
                int n = y * width + x;
                auto p = cellPos(x, y);
                if (distance[n] < 0 && chunks_.count({p.cx, p.cy}) && Tile(p) == 0)
                {
                    distance[n] = distance[c] + 1;
                    open.push(n);
                }
            }
        }
        for (auto& e : farming_.enemies)
        {
            if (e.hp <= 0 || (!e.boss && std::hypot(DX(e.pos, player_), DY(e.pos, player_)) > 12))
                continue;
            e.hurt = std::max(0.0, e.hurt - dt);
            e.cooldown = std::max(0.0, e.cooldown - dt);
            double d = std::hypot(DX(e.pos, player_), DY(e.pos, player_));
            if (e.attack > 0)
            {
                e.attack = std::max(0.0, e.attack - dt);
                const double hitTime = e.boss ? .45 : .5;
                if (e.pending && e.attack <= hitTime)
                {
                    e.pending = false;
                    bool hit =
                        e.boss ? std::hypot(DX(e.aim, player_), DY(e.aim, player_)) < 2.6 : d < 1.4;
                    if (hit && hurtAnim_ <= 0)
                    {
                        hp_ -= e.boss ? 28 : 9;
                        hurtAnim_ = .38;
                        interactAnim_ = 0;
                        if (hp_ <= 0)
                        {
                            Die();
                            return;
                        }
                    }
                }
                continue;
            }
            if (d < (e.boss ? 5.0 : 1.25) && e.cooldown <= 0)
            {
                e.attack = e.boss ? 1.45 : .75;
                e.cooldown = e.boss ? 2.0 : 1.1;
                e.pending = true;
                e.aim = player_;
                double face = DX(player_, e.pos) - DY(player_, e.pos);
                if (std::abs(face) > .05)
                    e.facing = face < 0 ? -1.f : 1.f;
                continue;
            }
            if (e.boss)
            {
                if (d > 1.1)
                    PursueBoss(e, dt);
                continue;
            }
            if (d > 1.1 && e.hurt <= 0)
            {
                int x = int(std::floor(DX(e.pos, player_) + player_.x - std::floor(player_.x))) +
                        radius;
                int y = int(std::floor(DY(e.pos, player_) + player_.y - std::floor(player_.y))) +
                        radius;
                if (x < 1 || y < 1 || x >= width - 1 || y >= width - 1)
                    continue;
                int current = y * width + x, best = current;
                for (int i = 0; i < 4; ++i)
                {
                    int c = (y + ny[i]) * width + x + nx[i];
                    if (distance[c] >= 0 && (distance[best] < 0 || distance[c] < distance[best]))
                        best = c;
                }
                Position target = best == center ? player_ : cellPos(best % width, best / width);
                double dx = DX(target, e.pos), dy = DY(target, e.pos), len = std::hypot(dx, dy);
                if (len > .01)
                {
                    double speed = e.boss ? 1.0 : 1.5;
                    Position p = e.pos;
                    p.x += dx / len * std::min(len, speed * dt);
                    p.y += dy / len * std::min(len, speed * dt);
                    Normalize(p);
                    if (Tile(p) == 0)
                        e.pos = p;
                }
            }
        }
        const double pickupRadius = 2.5 + std::min(2.5, (farming_.level - 1) * .12);
        for (auto& item : farming_.loot)
        {
            if (item.amount <= 0)
                continue;
            double d = std::hypot(DX(item.pos, player_), DY(item.pos, player_));
            if (d < pickupRadius)
            {
                if (d < .35)
                {
                    if (item.kind == LootKind::Soul)
                        GainXP(item.amount);
                    else if (item.kind == LootKind::Shard)
                        farming_.shards += item.amount;
                    else
                        hp_ = std::min(MaxHealth(), hp_ + item.amount);
                    item.amount = 0;
                    ++farming_.harvested;
                }
                else
                {
                    double speed = std::min(d, dt * (5 + 5 / (d + .5)));
                    item.pos.x += DX(player_, item.pos) / d * speed;
                    item.pos.y += DY(player_, item.pos) / d * speed;
                    Normalize(item.pos);
                }
            }
        }
        farming_.loot.erase(std::remove_if(farming_.loot.begin(),
                                           farming_.loot.end(),
                                           [](const Loot& l)
                                           {
                                               return l.amount <= 0;
                                           }),
                            farming_.loot.end());
        if (!farming_.bossSpawned && farming_.level >= 5)
        {
            FarmingEnemy boss;
            boss.boss = true;
            boss.hp = 450;
            boss.pos.cx = 0;
            boss.pos.x = 8;
            boss.pos.y = 8;
            boss.aim = boss.pos;
            farming_.enemies.push_back(boss);
            farming_.bossSpawned = true;
            message_ = "The Hollow Warden awakens at the world center (0, 0) and is hunting you!";
            Save();
        }
    }

    void Game::PursueBoss(FarmingEnemy& enemy, double dt)
    {
        // Navigate one chunk at a time, including unloaded chunks. No aggro/leash distance.
        Key key = {enemy.pos.cx, enemy.pos.cy};
        const auto loaded = chunks_.find(key);
        Chunk generated;
        if (loaded == chunks_.end())
            generated = GenerateChunk(key);
        const Chunk& chunk = loaded == chunks_.end() ? generated : loaded->second;
        int gx = int(player_.x), gy = int(player_.y);
        int exitX = 0, exitY = 0;
        if (enemy.pos.cx < player_.cx)
        {
            gx = 15;
            gy = 8;
            exitX = 1;
        }
        else if (enemy.pos.cx > player_.cx)
        {
            gx = 0;
            gy = 8;
            exitX = -1;
        }
        else if (enemy.pos.cy < player_.cy)
        {
            gx = 8;
            gy = 15;
            exitY = 1;
        }
        else if (enemy.pos.cy > player_.cy)
        {
            gx = 8;
            gy = 0;
            exitY = -1;
        }
        int start = int(enemy.pos.y) * Side + int(enemy.pos.x), goal = gy * Side + gx;
        int distances[Side * Side];
        std::fill(distances, distances + Side * Side, -1);
        std::queue<int> open;
        distances[goal] = 0;
        open.push(goal);
        const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
        while (!open.empty())
        {
            int cell = open.front();
            open.pop();
            for (int i = 0; i < 4; ++i)
            {
                int x = cell % Side + dx[i], y = cell / Side + dy[i];
                if (x < 0 || y < 0 || x >= Side || y >= Side)
                    continue;
                int next = y * Side + x;
                if (distances[next] < 0 && chunk.tiles[next] == 0)
                {
                    distances[next] = distances[cell] + 1;
                    open.push(next);
                }
            }
        }
        int best = start;
        for (int i = 0; i < 4; ++i)
        {
            int x = start % Side + dx[i], y = start / Side + dy[i];
            if (x < 0 || y < 0 || x >= Side || y >= Side)
                continue;
            int next = y * Side + x;
            if (distances[next] >= 0 && (distances[best] < 0 || distances[next] < distances[best]))
                best = next;
        }
        Position target = enemy.pos;
        target.x = best % Side + .5;
        target.y = best / Side + .5;
        if (start == goal)
        {
            if (exitX || exitY)
            {
                // Reach the center of the border cell before crossing into the next chunk.
                if (std::hypot(target.x - enemy.pos.x, target.y - enemy.pos.y) < .1)
                {
                    target.x += exitX;
                    target.y += exitY;
                }
            }
            else
                target = player_;
        }
        double x = DX(target, enemy.pos), y = DY(target, enemy.pos), len = std::hypot(x, y);
        if (len > .001)
        {
            double step = std::min(len, 3.8 * dt);
            enemy.pos.x += x / len * step;
            enemy.pos.y += y / len * step;
            Normalize(enemy.pos);
            double face = x - y;
            if (std::abs(face) > .05)
                enemy.facing = face < 0 ? -1.f : 1.f;
        }
    }

    void Game::DrawFarmingEnemy(Renderer& r, const FarmingEnemy& e)
    {
        Point p = Project(e.pos, r);
        // Reuse the same pose animation with per-enemy timers.
        const auto oldAttack = enemyAttackAnim_, oldHurt = enemyHurtAnim_;
        const auto oldFacing = enemyFacingSide_;
        enemyAttackAnim_ = e.attack;
        if (e.boss)
        {
            // Stretch boss anticipation to one second, then play the slash and recovery.
            enemyAttackAnim_ =
                e.attack > .45 ? .75 * (1 - (1.45 - e.attack) / 3) : e.attack / .45 * .5;
        }
        enemyHurtAnim_ = e.hurt;
        enemyFacingSide_ = e.facing;
        if (e.boss)
        {
            r.Polygon({{p.x - 24, p.y - 14},
                       {p.x - 28, p.y - 56},
                       {p.x, p.y - 72},
                       {p.x + 28, p.y - 56},
                       {p.x + 24, p.y - 14}},
                      Color(.24f, .12f, .18f));
        }
        Person(r, p, e.boss ? Color(.5f, .2f, .25f) : Color(.29f, .14f, .20f), false, true);
        float maxHP = e.boss ? 450.f : 24.f;
        r.Rect(p.x - 20, p.y - 57, 40, 3, Color(.15f, .12f, .13f));
        r.Rect(p.x - 20, p.y - 57, 40 * e.hp / maxHP, 3, Color(.8f, .3f, .3f));
        if (e.boss)
            r.Text(p.x - 56, p.y - 79, "HOLLOW WARDEN", Color(.95f, .5f, .38f));
        enemyAttackAnim_ = oldAttack;
        enemyHurtAnim_ = oldHurt;
        enemyFacingSide_ = oldFacing;
    }

    void Game::DrawFarmingHUD(Renderer& r)
    {
        const Color gold(.88f, .69f, .36f), ink(.8f, .83f, .8f);
        r.Rect(24, 103, 510, 97, Color(.04f, .06f, .07f, .94f));
        r.Text(38, 124, "LEVEL 1 / THE ASHEN APPROACH", gold);
        std::ostringstream stats;
        stats << "LV " << farming_.level << "   XP " << farming_.xp << "/" << NextXP()
              << "   WAND +" << farming_.weapon << "   SHARDS " << farming_.shards;
        r.Text(38, 145, stats.str(), ink);
        std::ostringstream combat;
        combat << "DMG " << ProjectileDamage() << "   CD " << std::fixed << std::setprecision(2)
               << FireCooldown() << "s   RANGE 8   AUTO " << (autoFire_ ? "ON" : "OFF");
        r.Text(38, 165, combat.str(), ink);
        r.Rect(38, 179, 475, 4, Color(.16f, .22f, .22f));
        r.Rect(38, 179, 475.f * farming_.xp / NextXP(), 4, Color(.35f, .7f, 1.f));
        std::string objective;
        if (farming_.cleared)
            objective = "COMPLETE - Boss defeated. Free exploration continues.";
        else if (farming_.level < 5)
            objective = "Reach level 5 to awaken the boss at the world center. [N] New game";
        else
            objective = "The Warden is hunting you without a distance limit. [N] New game";
        r.Text(28, float(r.Height() - 23), objective, gold);
        if (farming_.bossSpawned && !farming_.cleared)
        {
            for (const auto& e : farming_.enemies)
                if (e.boss && e.hp > 0)
                {
                    Point q = Project(e.pos, r);
                    if (q.x < 0 || q.x > r.Width() || q.y < 90 || q.y > r.Height() - 100)
                    {
                        q.x = std::max(560.f, std::min(float(r.Width() - 150), q.x));
                        q.y = std::max(225.f, std::min(float(r.Height() - 130), q.y));
                        r.Text(q.x - 30, q.y, "BOSS APPROACHING", Color(1, .4f, .3f));
                    }
                    r.Rect(28, 210, 300, 5, Color(.2f, .13f, .13f));
                    r.Rect(28, 210, 300.f * e.hp / 450.f, 5, Color(.8f, .25f, .28f));
                }
        }
        if (levelFlash_ > 0)
            r.Text(float(r.Width() / 2 - 45), 230, "LEVEL UP", Color(1, .85f, .45f), true);
    }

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
        for (const auto& e : farming_.enemies)
        {
            pos(e.pos);
            s << e.hp << ' ' << e.boss << '\n';
        }
        s << farming_.loot.size() << '\n';
        for (const auto& l : farming_.loot)
        {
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
            FarmingEnemy e;
            if (!pos(e.pos) || !(s >> e.hp >> e.boss) || e.hp < 0 || e.hp > (e.boss ? 450 : 24))
                return false;
            e.aim = e.pos;
            if (e.boss)
            {
                ++bosses;
                if (e.hp > 0)
                    ++liveBosses;
            }
            f.enemies.push_back(e);
        }
        if (bosses != (f.bossSpawned ? 1 : 0) || (f.cleared && liveBosses != 0) ||
            (f.bossSpawned && !f.cleared && liveBosses != 1))
            return false;
        if (!(s >> count) || count > 1000000)
            return false;
        for (size_t i = 0; i < count; ++i)
        {
            Loot l;
            int kind;
            if (!pos(l.pos) || !(s >> kind >> l.amount) || kind < 0 || kind > 2 || l.amount < 1 ||
                l.amount > 1000)
                return false;
            l.kind = static_cast<LootKind>(kind);
            f.loot.push_back(l);
        }
        farming_ = std::move(f);
        return true;
    }
} // namespace ash
