#include "stdafx.h"
#include "Game.h"
#include "GameUI.h"
#include <cmath>
#include <algorithm>

namespace ash
{
    bool Game::RestoreWalkablePosition(Position& position)
    {
        const auto chunk = chunks_.find({position.cx, position.cy});
        if (chunk == chunks_.end() || Tile(position) == 0)
            return false;
        Position best = position;
        double distance = double(Side * Side * 2);
        for (int y = 0; y < Side; ++y)
            for (int x = 0; x < Side; ++x)
            {
                if (chunk->second.tiles[y * Side + x] != 0)
                    continue;
                const double dx = x + .5 - position.x, dy = y + .5 - position.y;
                if (dx * dx + dy * dy < distance)
                {
                    distance = dx * dx + dy * dy;
                    best.x = x + .5;
                    best.y = y + .5;
                }
            }
        position = best;
        return true;
    }

    bool Game::IsVillage(Key key) const
    {
        const Key village = VillageKey(key);
        return village.first != 1000000000001LL;
    }

    std::string Game::VillageName(Key key) const
    {
        const auto centers = VillageCenters();
        const Key center = VillageKey(key);
        const char* names[] = {"첫불 마을",
                               "솔바람 마을",
                               "여울 마을",
                               "달빛 마을",
                               "돌샘 마을",
                               "안개 마을",
                               "노을 마을"};
        for (size_t i = 0; i < centers.size(); ++i)
            if (centers[i] == center)
                return names[i];
        return "황야";
    }

    void Game::PopulateVillage(Key key)
    {
        if (loadFailed_ || !society_.villages.count(key))
            return;
        int count = 0;
        for (const auto& n : npcs_)
            if (n->social.native && VillageKey({n->social.home.cx, n->social.home.cy}) == key)
                ++count;
        while (count < SocietyConfig::StartingPopulation && nextId_ < 999999)
        {
            const int slot = FreeHouse(key);
            if (slot < 0)
                break;
            auto n = std::make_shared<NPCActor>();
            n->id = nextId_++;
            auto& a = n->social;
            a.house = slot;
            a.home = HousePosition(key, slot, true);
            n->pos = a.home;
            a.native = true;
            a.preference = int((Hash(Coord(n->id), 71) ^ farming_.seed) % 7);
            a.planDelay = 2 + double(n->id % 17);
            a.migrationDelay = 45 + double(n->id % 60);
            a.hunger = SocietyConfig::InitialHunger + (count % 3) * SocietyConfig::HungerVariation;
            // Occupation and personal survival preference are independent.
            const unsigned roll = unsigned((Hash(Coord(n->id), 89) ^ farming_.seed) % 10);
            a.role = roll < 5   ? SocialRole::Producer
                     : roll < 8 ? SocialRole::Merchant
                                : SocialRole::Guard;
            if (count == 0)
                a.role = SocialRole::Producer;
            if (count == 1)
                a.role = SocialRole::Merchant;
            if (count == 2)
                a.role = SocialRole::Guard;
            npcs_.push_back(n);
            ++count;
            SocialEventLog("resident_created preference=" + std::string(TendencyName(a.preference)),
                           n->id,
                           0,
                           n->pos);
        }
        SocialEventLog("settlement_ready population=" + std::to_string(count),
                       0,
                       0,
                       Position{key.first, key.second, 8.5, 8.5});
    }

    Position Game::VillageHome(const Position& from) const
    {
        const Key key = NearestVillage(from);
        return Position{key.first, key.second, 8.5, 8.5};
    }

    void Game::DrawMapRegion(Renderer& r, Key key, float x, float y, float size)
    {
        const bool known = visited_.count(key) || IsVillage(key);
        r.Rect(x, y, size, size, known ? Color(.24f, .33f, .27f) : Color(.08f, .12f, .12f));
        if (known)
        {
            const auto loaded = chunks_.find(key);
            const Chunk* terrain = nullptr;
            if (loaded != chunks_.end())
                terrain = &loaded->second;
            else
            {
                auto cached = mapTerrainCache_.find(key);
                if (cached == mapTerrainCache_.end())
                {
                    if (mapTerrainCache_.size() >= 2048)
                        mapTerrainCache_.erase(mapTerrainCache_.begin());
                    cached = mapTerrainCache_.emplace(key, GenerateChunk(key)).first;
                }
                terrain = &cached->second;
            }
            const float tile = size / Side;
            // Map axes are world X/Y, independently of the isometric play camera.
            for (int row = 0; row < Side; ++row)
                for (int column = 0; column < Side;)
                {
                    auto style = [&](int c)
                    {
                        const int value = terrain->tiles[row * Side + c];
                        return value == 0 && (c == 7 || c == 8 || row == 7 || row == 8) ? 4 : value;
                    };
                    const int kind = style(column);
                    int end = column + 1;
                    while (end < Side && style(end) == kind)
                        ++end;
                    const Color colors[] = {Color(.24f, .33f, .27f),
                                            Color(.10f, .22f, .15f),
                                            Color(.15f, .32f, .43f),
                                            Color(.7f, .43f, .25f),
                                            Color(.52f, .47f, .32f)};
                    if (kind != 0)
                        r.Rect(x + column * tile,
                               y + row * tile,
                               (end - column) * tile,
                               tile,
                               colors[kind]);
                    column = end;
                }
        }
        if (society_.villages.count(key))
        {
            const float cx = x + size * .5f, cy = y + size * .5f, mark = std::min(4.f, size * .16f);
            r.Polygon({{cx, cy - mark}, {cx + mark, cy}, {cx, cy + mark}, {cx - mark, cy}},
                      ui::Gold());
        }
        if (key == Key{player_.cx, player_.cy})
            r.Ellipse(x + float(player_.x / Side) * size,
                      y + float(player_.y / Side) * size,
                      2.5f,
                      2.5f,
                      Color(1, .35f, .25f));
    }

    void Game::DrawWorldMap(Renderer& r)
    {
        if (!mapOpen_)
            return;
        r.Rect(0, 0, float(r.Width()), float(r.Height()), Color(0, 0, 0, .8f));
        const float x = 36, y = 32, width = float(r.Width() - 72), height = float(r.Height() - 64);
        ui::Panel(r, x, y, width, height);
        r.Text(x + 24, y + 38, "여행자의 지도", ui::Gold(), true);
        r.Text(x + 24,
               y + 66,
               "금빛 마름모: 마을   붉은 점: 현재 위치   어두운 땅: 미발견",
               ui::Muted());
        const int count = mapRadius_ * 2 + 1;
        const float cell = std::min((width - 48) / count, (height - 168) / count);
        const float left = x + (width - count * cell) * .5f, top = y + 82;
        for (int row = -mapRadius_; row <= mapRadius_; ++row)
            for (int column = -mapRadius_; column <= mapRadius_; ++column)
            {
                const Key key{mapCenter_.first + column, mapCenter_.second + row};
                const float px = left + (column + mapRadius_) * cell,
                            py = top + (row + mapRadius_) * cell;
                DrawMapRegion(r, key, px, py, cell - 1);
            }
        r.Text(x + 24,
               y + height - 62,
               "지도 중심 " + std::to_string(mapCenter_.first) + ", " +
                   std::to_string(mapCenter_.second) +
                   (society_.development.count(VillageKey(mapCenter_))
                        ? " · " + VillageName(mapCenter_) + " · 마을 단계 " +
                              std::to_string(VillageLevel(mapCenter_)) + " · " +
                              TendencyName(society_.development.at(VillageKey(mapCenter_)).tendency)
                        : ""),
               ui::Ink());
        r.Text(x + 24,
               y + height - 36,
               "WASD 지도 이동   + / - 확대·축소   C 현재 위치   M / ESC 닫기",
               ui::Gold());
        r.Text(x + 24,
               y + height - 13,
               "지도에서는 시간이 멈춥니다. 미발견 지역은 탐험하면 기록됩니다.",
               ui::Muted());
    }
} // namespace ash
