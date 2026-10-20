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

    void Game::PursueBoss(EnemyActor& enemy, double dt)
    {
        // Keep a waypoint until its center is reached. Re-selecting at the border
        // used to alternate between the exit center and the next chunk every frame.
        auto advance = [&]()
        {
            const double x = DX(enemy.navigationTarget, enemy.pos);
            const double y = DY(enemy.navigationTarget, enemy.pos);
            const double length = std::hypot(x, y);
            const double step = std::min(length, 3.8 * std::max(0.0, dt));
            if (length > .000001)
            {
                enemy.pos.x += x / length * step;
                enemy.pos.y += y / length * step;
                Normalize(enemy.pos);
                const double face = (x - y) / length;
                if (std::abs(face) > .1)
                    enemy.facing = face < 0 ? -1.f : 1.f;
            }
            if (length <= step + .000001)
                enemy.hasNavigationTarget = false;
        };
        if (enemy.hasNavigationTarget)
        {
            advance();
            return;
        }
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
        if (distances[start] < 0)
            return;
        Normalize(target);
        enemy.navigationTarget = target;
        enemy.hasNavigationTarget = true;
        advance();
    }

    void Game::BuildFlowField()
    { // Local flow field: every pursuing enemy follows traversable cells, not a straight line
        // through trees.
        const int radius = 12, width = radius * 2 + 1;
        int* distance = flowDistance_.data();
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
    }

} // namespace ash
