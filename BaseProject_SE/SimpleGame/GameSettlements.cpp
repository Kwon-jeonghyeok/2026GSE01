#include "stdafx.h"
#include "Game.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <limits>
#include <functional>

namespace ash
{
    const char* TendencyName(int value)
    {
        const char* names[] = {"협동", "교역", "수호", "탐구", "자급", "개척", "균형"};
        return names[std::max(0, std::min(6, value))];
    }

    std::array<Key, 7> Game::VillageCenters()
    {
        return {{{0, 0}, {7, 0}, {4, 7}, {-3, 7}, {-7, 0}, {-3, -7}, {4, -7}}};
    }

    Key Game::VillageKey(Key chunk) const
    {
        for (const auto& key : VillageCenters())
            if (std::abs(chunk.first - key.first) <= 1 && std::abs(chunk.second - key.second) <= 1)
                return key;
        return {1000000000001LL, 1000000000001LL};
    }

    Key Game::NearestVillage(const Position& from) const
    {
        Key best{0, 0};
        double distance = std::numeric_limits<double>::max();
        for (const auto& key : VillageCenters())
        {
            Position center{key.first, key.second, 8.5, 8.5};
            const double d = std::hypot(DX(center, from), DY(center, from));
            if (d < distance)
            {
                best = key;
                distance = d;
            }
        }
        return best;
    }

    Position Game::HousePosition(Key village, int slot, bool door) const
    {
        const int chunk = slot / 9, cell = slot % 9;
        const double axis[] = {3.5, 6.5, 12.5};
        return {village.first + chunk % 3 - 1,
                village.second + chunk / 3 - 1,
                axis[cell % 3],
                axis[cell / 3] + (door ? 1.0 : 0.0)};
    }

    int Game::FreeHouse(Key village, std::uint64_t ignore) const
    {
        bool occupied[SocietyConfig::HouseCapacity]{};
        for (const auto& n : npcs_)
        {
            const auto& a = n->social;
            if (a.health <= 0 || n->id == ignore)
                continue;
            if (VillageKey({a.home.cx, a.home.cy}) == village && a.house >= 0 &&
                a.house < SocietyConfig::HouseCapacity)
                occupied[a.house] = true;
            if (a.journey == 3 && a.journeyVillage == village && a.reservedHouse >= 0 &&
                a.reservedHouse < SocietyConfig::HouseCapacity)
                occupied[a.reservedHouse] = true;
        }
        // Spread the initial thirty homes across all nine chunks.
        for (int row = 0; row < 9; ++row)
            for (int chunk = 0; chunk < 9; ++chunk)
                if (!occupied[chunk * 9 + row])
                    return chunk * 9 + row;
        return -1;
    }

    void Game::RefreshVillage(Key village)
    {
        if (society_.villages.count(village))
            dirtyVillages_.insert(village);
    }

    void Game::FlushVillageChanges()
    {
        for (const Key village : dirtyVillages_)
            for (Coord y = village.second - 1; y <= village.second + 1; ++y)
                for (Coord x = village.first - 1; x <= village.first + 1; ++x)
                {
                    const Key key{x, y};
                    auto chunk = chunks_.find(key);
                    if (chunk != chunks_.end())
                        chunk->second = GenerateChunk(key);
                    auto actor = chunkActors_.find(key);
                    if (actor != chunkActors_.end())
                    {
                        scene_.Remove(actor->second);
                        chunkActors_.erase(actor);
                    }
                    mapTerrainCache_.erase(key);
                }
        if (!dirtyVillages_.empty())
            RestoreWalkablePosition(player_);
        dirtyVillages_.clear();
    }

    void Game::InitializeSettlements()
    {
        if (society_.settlementLayout == 1)
            return;
        const auto centers = VillageCenters();
        const auto oldProgress = society_.development;
        society_.villages.clear();
        society_.development.clear();
        for (size_t i = 0; i < centers.size(); ++i)
        {
            society_.villages.insert(centers[i]);
            society_.development[centers[i]].tendency = int((i + (farming_.seed % 7)) % 7);
            society_.development[centers[i]].postClock = 5 + double(i * 3);
            society_.development[centers[i]].courierClock = 15 + double(i * 5);
        }
        for (const auto& old : oldProgress)
        {
            const Key key = NearestVillage(Position{old.first.first, old.first.second, 8.5, 8.5});
            auto& progress = society_.development[key];
            progress.level = std::max(progress.level, old.second.level);
            progress.materials =
                std::min(SocietyConfig::MaxStock, progress.materials + old.second.materials);
        }
        // Clear old lot assignments before allocating; preserve all identities, relations and
        // deaths.
        for (auto& n : npcs_)
            n->social.house = -1;
        size_t natives = 0;
        for (auto& n : npcs_)
        {
            auto& a = n->social;
            Key key = a.native ? centers[(natives++ / 30) % 7] : NearestVillage(n->pos);
            int slot = FreeHouse(key, n->id);
            if (slot < 0)
                for (const auto& candidate : centers)
                    if ((slot = FreeHouse(candidate, n->id)) >= 0)
                    {
                        key = candidate;
                        break;
                    }
            if (slot < 0)
                continue;
            a.house = slot;
            a.home = HousePosition(key, slot, true);
            if (a.native)
                n->pos = a.home;
            a.preference = int((Hash(Coord(n->id), 71) ^ farming_.seed) % 7);
            a.knowledge.clear();
            a.cargo.clear();
            a.journey = 0;
            a.journeyPath.clear();
            a.hasGoal = a.hasWaypoint = false;
            a.ambition = CitizenGoal::None;
            a.migrationDelay = 45 + double(n->id % 60);
        }
        society_.settlementLayout = 1;
        for (const auto& key : centers)
            PopulateVillage(key);
        for (auto& n : npcs_)
        {
            const Key key = VillageKey({n->social.home.cx, n->social.home.cy});
            if (society_.villages.count(key))
                n->social.knowledge[key] = ObserveVillage(key);
        }
        for (const auto& key : centers)
            RefreshVillage(key);
        FlushVillageChanges();
        if (migrateSave_)
            SocialEventLog("settlement_layout_migrated", 0, 0, player_);
    }

    bool Game::InterVillageRoad(Coord x, Coord y) const
    {
        const auto centers = VillageCenters();
        for (size_t i = 0; i < centers.size(); ++i)
            for (size_t j = i + 1; j < centers.size(); ++j)
            {
                double ax = double(centers[i].first * 16) + 8,
                       ay = double(centers[i].second * 16) + 8;
                double bx = double(centers[j].first * 16) + 8,
                       by = double(centers[j].second * 16) + 8;
                const double dx = bx - ax, dy = by - ay;
                if (std::hypot(dx, dy) > 132)
                    continue;
                // Nearest gates on the 48x48 settlement boundaries.
                if (std::abs(dx) >= 48)
                {
                    ax += (dx > 0 ? 24 : -24);
                    bx -= (dx > 0 ? 24 : -24);
                }
                else
                {
                    const double mid = (ax + bx) * .5;
                    ax = bx = mid;
                }
                if (std::abs(dy) >= 48)
                {
                    ay += (dy > 0 ? 24 : -24);
                    by -= (dy > 0 ? 24 : -24);
                }
                else
                {
                    const double mid = (ay + by) * .5;
                    ay = by = mid;
                }
                const double vx = bx - ax, vy = by - ay, length = vx * vx + vy * vy;
                if (length < 1)
                    continue;
                const double t = std::max(
                    0.0, std::min(1.0, ((x + .5 - ax) * vx + (y + .5 - ay) * vy) / length));
                if (std::hypot(x + .5 - ax - t * vx, y + .5 - ay - t * vy) <= 1.2)
                    return true;
            }
        return false;
    }

    VillageReport Game::ObserveVillage(Key key) const
    {
        VillageReport report;
        const auto progress = society_.development.find(key);
        if (progress != society_.development.end())
        {
            report.tendency = progress->second.tendency;
            report.level = progress->second.level;
        }
        report.population = 0;
        for (const auto& n : npcs_)
            if (n->social.health > 0 && VillageKey({n->social.home.cx, n->social.home.cy}) == key)
                ++report.population;
        report.observed = society_.time;
        return report;
    }

    void Game::ReceiveReports(NPCActor& n, const std::map<Key, VillageReport>& reports)
    {
        for (const auto& entry : reports)
        {
            auto old = n.social.knowledge.find(entry.first);
            if (old == n.social.knowledge.end() || old->second.observed < entry.second.observed)
                n.social.knowledge[entry.first] = entry.second;
        }
    }

    void Game::DeliverReports(Key village,
                              const std::map<Key, VillageReport>& reports,
                              const char* source)
    {
        int recipients = 0;
        for (auto& n : npcs_)
            if (n->social.health > 0 && VillageKey({n->pos.cx, n->pos.cy}) == village)
            {
                ReceiveReports(*n, reports);
                ++recipients;
            }
        SocialEventLog(std::string(source) + " recipients=" + std::to_string(recipients),
                       0,
                       0,
                       Position{village.first, village.second, 8.5, 8.5});
    }

    bool Game::TryStartMigration(NPCActor& n)
    {
        auto& a = n.social;
        if (a.journey || a.migrationDelay > 0 || a.health < CitizenMaxHealth(a) / 2 ||
            a.inventory.food < 2)
            return false;
        const Key current = VillageKey({a.home.cx, a.home.cy});
        const auto own = a.knowledge.find(current);
        if (own != a.knowledge.end() && own->second.tendency == a.preference)
            return false;
        for (const auto& info : a.knowledge)
        {
            if (info.first == current || info.second.tendency != a.preference ||
                society_.time - info.second.observed > 600)
                continue;
            const int slot = FreeHouse(info.first, n.id);
            if (slot < 0)
                continue;
            a.journey = 3;
            a.journeyVillage = info.first;
            a.reservedHouse = slot;
            a.target = 0;
            a.journeyPath.clear();
            a.journeyStep = 0;
            a.hasGoal = a.hasWaypoint = false;
            a.cargo = a.knowledge;
            a.ambition = CitizenGoal::None;
            SetSocialAction(n, SocialAction::Migrate);
            SocialEventLog("migration_depart to=" + std::to_string(info.first.first) + "," +
                               std::to_string(info.first.second) +
                               " preference=" + TendencyName(a.preference),
                           n.id,
                           0,
                           n.pos);
            return true;
        }
        a.migrationDelay = 15;
        return false;
    }

    void Game::UpdateSettlementNetwork(double dt)
    {
        journeyPlansThisFrame_ = 0;
        if (society_.settlementLayout != 1)
            return;
        for (auto& n : npcs_)
            if (n->social.health > 0)
                n->social.migrationDelay = std::max(0.0, n->social.migrationDelay - dt);
        for (auto it = society_.letters.begin(); it != society_.letters.end();)
        {
            it->remaining -= dt;
            if (it->remaining > 0)
            {
                ++it;
                continue;
            }
            DeliverReports(it->to, it->reports, "letter_delivered");
            it = society_.letters.erase(it);
        }
        society_.networkClock += dt;
        if (society_.networkClock < 5)
            return;
        const double elapsed = society_.networkClock;
        society_.networkClock = 0;
        const auto centers = VillageCenters();
        for (size_t i = 0; i < centers.size(); ++i)
        {
            const Key home = centers[i];
            auto& village = society_.development[home];
            village.postClock = std::max(0.0, village.postClock - elapsed);
            village.courierClock = std::max(0.0, village.courierClock - elapsed);
            std::map<Key, VillageReport> reports;
            reports[home] = ObserveVillage(home);
            NPCActor* courier = nullptr;
            for (auto& n : npcs_)
            {
                auto& a = n->social;
                if (a.health <= 0 || VillageKey({n->pos.cx, n->pos.cy}) != home)
                    continue;
                a.knowledge[home] = reports[home];
                for (const auto& entry : a.knowledge)
                    if (!reports.count(entry.first) ||
                        reports[entry.first].observed < entry.second.observed)
                        reports[entry.first] = entry.second;
                if (!courier && VillageKey({a.home.cx, a.home.cy}) == home &&
                    a.role == SocialRole::Merchant && !a.journey &&
                    a.health >= CitizenMaxHealth(a) / 2)
                    courier = n.get();
            }
            const Key target = centers[(i + 1) % centers.size()];
            if (village.postClock <= 0 && society_.letters.size() < 64)
            {
                VillageLetter letter;
                letter.id = society_.nextLetter++;
                letter.from = home;
                letter.to = target;
                letter.reports = reports;
                Position from{home.first, home.second, 8.5, 8.5},
                    to{target.first, target.second, 8.5, 8.5};
                letter.remaining = 10 + std::hypot(DX(to, from), DY(to, from)) / 6.0;
                society_.letters.push_back(letter);
                village.postClock = 35;
                ++village.dispatch;
                SocialEventLog("letter_sent id=" + std::to_string(letter.id) +
                                   " to=" + std::to_string(target.first) + "," +
                                   std::to_string(target.second),
                               0,
                               0,
                               from);
            }
            if (village.courierClock <= 0 && courier)
            {
                auto& a = courier->social;
                a.journey = 1;
                a.journeyVillage = target;
                a.cargo = reports;
                a.journeyPath.clear();
                a.journeyStep = 0;
                a.target = 0;
                a.hasGoal = a.hasWaypoint = false;
                village.courierClock = 90;
                SetSocialAction(*courier, SocialAction::Deliver);
                SocialEventLog("courier_depart", courier->id, 0, courier->pos);
            }
        }
        // Information spreads only between citizens who meet, not through a global knowledge table.
        for (size_t i = 0; i < npcs_.size(); ++i)
            for (size_t j = i + 1; j < npcs_.size(); ++j)
            {
                auto& a = *npcs_[i];
                auto& b = *npcs_[j];
                if (a.social.health <= 0 || b.social.health <= 0 || a.social.journey ||
                    b.social.journey || std::abs(a.pos.cx - b.pos.cx) > 1 ||
                    std::abs(a.pos.cy - b.pos.cy) > 1)
                    continue;
                if (std::hypot(DX(a.pos, b.pos), DY(a.pos, b.pos)) > 2.5)
                    continue;
                const size_t before = a.social.knowledge.size() + b.social.knowledge.size();
                const auto first = a.social.knowledge, second = b.social.knowledge;
                ReceiveReports(a, second);
                ReceiveReports(b, first);
                if (a.social.knowledge.size() + b.social.knowledge.size() > before)
                    SocialEventLog("npc_information", a.id, b.id, a.pos);
            }
        // Dormant residents may decide to migrate too; only their travel is simulated offscreen.
        for (auto& n : npcs_)
            if (n->social.health > 0 && !chunks_.count({n->pos.cx, n->pos.cy}))
                TryStartMigration(*n);
    }

    bool Game::BuildJourneyPath(NPCActor& n, const Position& destination)
    {
        auto& a = n.social;
        const Coord sx = n.pos.cx * 16 + Coord(std::floor(n.pos.x)),
                    sy = n.pos.cy * 16 + Coord(std::floor(n.pos.y));
        const Coord tx = destination.cx * 16 + Coord(std::floor(destination.x)),
                    ty = destination.cy * 16 + Coord(std::floor(destination.y));
        const Coord left = std::min(sx, tx) - 16, top = std::min(sy, ty) - 16;
        const Coord w = std::abs(sx - tx) + 33, h = std::abs(sy - ty) + 33;
        if (w > 512 || h > 512 || w * h > 200000)
            return false;
        const int width = int(w), height = int(h), start = int((sy - top) * w + sx - left),
                  target = int((ty - top) * w + tx - left);
        std::vector<int> parent(size_t(w * h), -1),
            cost(size_t(w * h), std::numeric_limits<int>::max());
        std::map<Key, Chunk> terrain;
        auto position = [&](int index)
        {
            Position p{0, 0, double(left + index % width) + .5, double(top + index / width) + .5};
            Normalize(p);
            return p;
        };
        auto walkable = [&](int index)
        {
            const Position p = position(index);
            const Key key{p.cx, p.cy};
            auto chunk = terrain.find(key);
            if (chunk == terrain.end())
                chunk = terrain.emplace(key, GenerateChunk(key)).first;
            return chunk->second.tiles[int(p.y) * 16 + int(p.x)] == 0;
        };
        using Entry = std::pair<int, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        cost[start] = 0;
        parent[start] = start;
        open.push({0, start});
        const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
        while (!open.empty())
        {
            const int cell = open.top().second;
            open.pop();
            if (cell == target)
                break;
            for (int i = 0; i < 4; ++i)
            {
                const int x = cell % width + dx[i], y = cell / width + dy[i];
                if (x < 0 || x >= width || y < 0 || y >= height)
                    continue;
                const int next = y * width + x;
                if (cost[next] <= cost[cell] + 1 || !walkable(next))
                    continue;
                cost[next] = cost[cell] + 1;
                parent[next] = cell;
                open.push({cost[next] + std::abs(x - target % width) + std::abs(y - target / width),
                           next});
            }
        }
        if (parent[target] < 0)
            return false;
        a.journeyPath.clear();
        a.journeyStep = 0;
        for (int cell = target; cell != start; cell = parent[cell])
            a.journeyPath.push_back(position(cell));
        std::reverse(a.journeyPath.begin(), a.journeyPath.end());
        return true;
    }

    bool Game::UpdateCitizenJourney(NPCActor& n, double dt)
    {
        auto& a = n.social;
        if (!a.journey)
            return false;
        a.hungerClock += dt;
        a.fatigue = std::min(100.0, a.fatigue + dt * .03);
        while (a.hungerClock >= SocietyConfig::HungerSeconds)
        {
            a.hungerClock -= SocietyConfig::HungerSeconds;
            a.hunger = std::min(100.0, a.hunger + 1);
            if (a.hunger >= SocietyConfig::EatAt && a.inventory.food > 0)
            {
                --a.inventory.food;
                a.hunger = std::max(0.0, a.hunger - SocietyConfig::EatRecovery);
            }
            if (a.hunger >= 100)
            {
                DamageCitizen(n, n.id, 1, "starvation");
                if (a.health <= 0)
                    return true;
            }
        }
        const Key destinationVillage =
            a.journey == 2 ? VillageKey({a.home.cx, a.home.cy}) : a.journeyVillage;
        Position destination{destinationVillage.first, destinationVillage.second, 8.5, 8.5};
        if (a.journey == 2)
            destination = a.home;
        if (a.journey == 3)
            destination = HousePosition(destinationVillage, a.reservedHouse, true);
        if (a.journeyPath.empty() &&
            std::hypot(DX(destination, n.pos), DY(destination, n.pos)) > .8)
        {
            a.decision -= dt;
            if (a.decision > 0)
                return true;
            if (journeyPlansThisFrame_ >= 2)
            {
                a.decision = .1;
                return true;
            }
            ++journeyPlansThisFrame_;
            ++socialPaths_;
            a.decision = 5;
            if (!BuildJourneyPath(n, destination))
            {
                SocialEventLog("journey_path_blocked", n.id, 0, n.pos);
                return true;
            }
        }
        double remaining = dt * SocietyConfig::WalkSpeed;
        while (remaining > 0 && a.journeyStep < a.journeyPath.size())
        {
            const Position& p = a.journeyPath[a.journeyStep];
            if (chunks_.count({p.cx, p.cy}) && Tile(p) != 0)
            {
                a.journeyPath.clear();
                a.journeyStep = 0;
                a.decision = 0;
                return true;
            }
            const double x = DX(p, n.pos), y = DY(p, n.pos), length = std::hypot(x, y);
            const double step = std::min(length, remaining);
            if (length > .00001)
            {
                n.pos.x += x / length * step;
                n.pos.y += y / length * step;
                Normalize(n.pos);
            }
            remaining -= step;
            if (length <= step + .00001)
                ++a.journeyStep;
        }
        a.goal = destination;
        a.hasGoal = true;
        SetSocialAction(n, a.journey == 3 ? SocialAction::Migrate : SocialAction::Deliver);
        if (a.journeyStep < a.journeyPath.size() ||
            std::hypot(DX(destination, n.pos), DY(destination, n.pos)) > .8)
            return true;
        a.journeyPath.clear();
        a.journeyStep = 0;
        if (a.journey == 1)
        {
            DeliverReports(destinationVillage, a.cargo, "courier_arrived");
            a.cargo.clear();
            a.cargo[destinationVillage] = ObserveVillage(destinationVillage);
            for (const auto& other : npcs_)
                if (other->social.health > 0 &&
                    VillageKey({other->pos.cx, other->pos.cy}) == destinationVillage)
                    for (const auto& report : other->social.knowledge)
                        if (!a.cargo.count(report.first) ||
                            a.cargo[report.first].observed < report.second.observed)
                            a.cargo[report.first] = report.second;
            ReceiveReports(n, a.cargo);
            a.journey = 2;
            a.decision = 0;
        }
        else
        {
            const Key old = VillageKey({a.home.cx, a.home.cy});
            if (a.journey == 3)
            {
                a.house = a.reservedHouse;
                a.reservedHouse = -1;
                a.home = destination;
                DeliverReports(destinationVillage, a.cargo, "migrant_information");
                a.knowledge[destinationVillage] = ObserveVillage(destinationVillage);
                RefreshVillage(old);
                RefreshVillage(destinationVillage);
                SocialEventLog("migration_arrived", n.id, 0, n.pos);
            }
            else
                DeliverReports(destinationVillage, a.cargo, "courier_returned");
            a.cargo.clear();
            a.journey = 0;
            a.hasGoal = a.hasWaypoint = false;
            a.migrationDelay = 120 + double(n.id % 60);
            SetSocialAction(n, SocialAction::Rest);
        }
        return true;
    }
} // namespace ash
