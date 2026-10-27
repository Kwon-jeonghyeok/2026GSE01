#include "stdafx.h"
#include "Game.h"
#include "GameActors.h"
#include <algorithm>
#include <cmath>

namespace ash
{
    void Game::SyncScene()
    {
        FlushVillageChanges();
        if (!terrainRoot_)
        {
            auto group = [&](const char* name)
            {
                auto actor = std::make_shared<Actor>();
                actor->name = name;
                actor->drawable = false;
                return scene_.Add(actor);
            };
            terrainRoot_ = group("Terrain");
            entityRoot_ = group("Entities");
            uiRoot_ = group("UI");
            playerActor_ = std::make_shared<PlayerActor>();
            scene_.Add(playerActor_, entityRoot_);
            scene_.Add(std::make_shared<HUDActor>(), uiRoot_);
        }
        playerActor_->pos = player_;
        for (auto it = chunkActors_.begin(); it != chunkActors_.end();)
        {
            if (!chunks_.count(it->first))
            {
                scene_.Remove(it->second);
                it = chunkActors_.erase(it);
            }
            else
                ++it;
        }
        for (const auto& entry : chunks_)
        {
            if (chunkActors_.count(entry.first))
                continue;
            auto chunk = std::make_shared<Actor>();
            chunk->drawable = false;
            chunk->name = "Chunk";
            chunk->pos.cx = entry.first.first;
            chunk->pos.cy = entry.first.second;
            ActorId parent = scene_.Add(chunk, terrainRoot_);
            chunkActors_[entry.first] = parent;
            for (int y = 0; y < Side; ++y)
                for (int x = 0; x < Side; ++x)
                {
                    auto floor = std::make_shared<EnvironmentActor>();
                    floor->name = "Ground";
                    floor->layer = ActorLayer::Ground;
                    floor->pos.x = x + .5;
                    floor->pos.y = y + .5;
                    floor->tile = entry.second.tiles[y * Side + x];
                    const auto h =
                        Hash(entry.first.first * Side + x, entry.first.second * Side + y);
                    floor->shade = float(h % 9) * .004f;
                    floor->road = x == 7 || x == 8 || y == 7 || y == 8 ||
                                  InterVillageRoad(entry.first.first * Side + x,
                                                   entry.first.second * Side + y);
                    floor->grass = floor->tile == 0 && h % 7 == 0 && !floor->road;
                    ActorId tileId = scene_.Add(floor, parent);
                    if (floor->tile == 0 && !floor->road && (floor->grass || h % 37 == 0))
                    {
                        auto prop = std::make_shared<EnvironmentActor>();
                        prop->name = "ArtNature";
                        prop->kind = EnvironmentKind::Prop;
                        prop->assetPart = floor->grass ? -4 : 0;
                        scene_.Add(prop, tileId);
                    }
                    if (floor->tile == 1)
                    {
                        auto tree = std::make_shared<EnvironmentActor>();
                        tree->name = "Tree";
                        tree->kind = EnvironmentKind::Tree;
                        tree->variant = int(h % 4);
                        scene_.Add(tree,
                                   tileId); // Inherits this tile's local position and chunk origin.
                    }
                }
            if (!IsVillage(entry.first) && Hash(entry.first.first, entry.first.second) % 7 == 0)
            {
                auto animal = std::make_shared<EnvironmentActor>();
                animal->name = "Wildlife";
                animal->kind = EnvironmentKind::Wildlife;
                animal->pos.x = 11.5;
                animal->pos.y = 10.5;
                scene_.Add(animal, parent);
            }
            if (society_.villages.count(entry.first))
            {
                const int ids[] = {2103, 2104, 2108, 2107, 2102, 2101, 2004};
                const double xs[] = {3.5, 6.5, 11.5, 10.5, 1.5, 1.5, 14.5};
                const double ys[] = {10.5, 10.5, 10.5, 3.5, 8.5, 10.5, 1.5};
                for (int i = 0; i < 7; ++i)
                {
                    auto prop = std::make_shared<EnvironmentActor>();
                    prop->name = "VillageProp";
                    prop->kind = EnvironmentKind::Prop;
                    prop->assetPart = ids[i];
                    prop->pos.x = xs[i];
                    prop->pos.y = ys[i];
                    scene_.Add(prop, parent);
                }
            }
            auto altar = std::make_shared<EnvironmentActor>();
            altar->name = "Altar";
            altar->kind = EnvironmentKind::Altar;
            altar->chunkKey = entry.first;
            altar->pos.x = 8.5;
            altar->pos.y = 6.5;
            altar->variant = int(Hash(entry.first.first, entry.first.second) % 3);
            scene_.Add(altar, parent);
            if (IsVillage(entry.first))
                for (const auto& npc : npcs_)
                {
                    const auto& social = npc->social;
                    if (social.health <= 0 || social.house < 0)
                        continue;
                    const Position home =
                        HousePosition(VillageKey({social.home.cx, social.home.cy}), social.house);
                    if (Key{home.cx, home.cy} != entry.first)
                        continue;
                    auto house = std::make_shared<EnvironmentActor>();
                    house->name = "Home " + std::to_string(npc->id);
                    house->kind = EnvironmentKind::House;
                    house->owner = npc->id;
                    house->pos.x = home.x;
                    house->pos.y = home.y;
                    scene_.Add(house, parent);
                }
        }
        std::set<ActorId> wanted;
        auto registerActor =
            [&](const std::shared_ptr<Actor>& actor, ActorPhase phase, const char* name)
        {
            actor->phase = phase;
            actor->name = name;
            wanted.insert(scene_.Add(actor, entityRoot_));
        };
        for (const auto& npc : npcs_)
            if (npc->social.health > 0)
                registerActor(npc, ActorPhase::Passive, npc->social.native ? "Resident" : "Echo");
        for (const auto& enemy : farming_.enemies)
        {
            if (enemy->hp <= 0)
                continue;
            registerActor(enemy, ActorPhase::Enemy, enemy->boss ? "Boss" : "Enemy");
            if (enemy->boss)
            {
                auto& id = telegraphActors_[enemy->Id()];
                if (!scene_.Contains(id))
                    id = scene_.Add(std::make_shared<TelegraphActor>(enemy), entityRoot_);
                auto telegraph = scene_.Find(id);
                telegraph->pos = enemy->aim;
                telegraph->visible = enemy->pending;
                wanted.insert(id);
            }
        }
        for (const auto& shot : projectiles_)
            if (shot->remaining > .0001)
                registerActor(shot, ActorPhase::ProjectileActor, "ProjectileActor");
        for (const auto& loot : farming_.loot)
            if (loot->amount > 0)
                registerActor(loot, ActorPhase::LootActor, "LootActor");
        for (auto id : dynamicActorIds_)
            if (!wanted.count(id))
                scene_.Remove(id);
        dynamicActorIds_ = std::move(wanted);
        for (auto it = telegraphActors_.begin(); it != telegraphActors_.end();)
        {
            if (!scene_.Contains(it->first))
                it = telegraphActors_.erase(it);
            else
                ++it;
        }
        projectiles_.erase(std::remove_if(projectiles_.begin(),
                                          projectiles_.end(),
                                          [](const auto& p)
                                          {
                                              return p->remaining <= .0001;
                                          }),
                           projectiles_.end());
        farming_.loot.erase(std::remove_if(farming_.loot.begin(),
                                           farming_.loot.end(),
                                           [](const auto& p)
                                           {
                                               return p->amount <= 0;
                                           }),
                            farming_.loot.end());
    }

    void EnvironmentActor::Draw(Game& game, Renderer& r, const Position& world) const
    {
        Point q = game.Project(world, r);
        if (kind == EnvironmentKind::Ground)
        {
            Color color = road ? Color(.28f + shade, .265f + shade, .22f + shade)
                               : Color(.18f + shade, .235f + shade, .20f + shade);
            if (tile == 2)
                color = Color(.12f, .205f + shade, .225f + shade);
            r.Polygon({{q.x - 32, q.y}, {q.x, q.y - 16}, {q.x + 32, q.y}, {q.x, q.y + 16}}, color);
            if (grass)
                r.Rect(q.x, q.y, 3, 2, Color(.36f, .39f, .29f));
        }
        else if (kind == EnvironmentKind::Tree)
        {
            if (!game.DrawEnvironmentArt(r, world, -1))
                game.Tree(r, q, variant);
        }
        else if (kind == EnvironmentKind::Prop)
        {
            if (!game.DrawEnvironmentArt(r, world, assetPart))
                r.Rect(q.x - 3, q.y - 4, 6, 4, Color(.3f, .35f, .25f));
        }
        else if (kind == EnvironmentKind::Wildlife)
            game.DrawEnvironmentArt(r, world, 0, true);
        else if (kind == EnvironmentKind::House)
        {
            const NPCActor* resident = game.Citizen(owner);
            const int part = resident && resident->social.role == SocialRole::Merchant ? -3 : -2;
            if (!game.DrawEnvironmentArt(r, world, part))
                game.House(r, q);
            if (std::hypot(game.DX(world, game.player_), game.DY(world, game.player_)) < 5)
                r.Text(q.x - 30,
                       q.y - 102,
                       "주민 " + std::to_string(owner) + "의 집",
                       Color(.9f, .8f, .6f));
        }
        else
        {
            const int kind = variant;
            const bool taken = game.collected_.count(chunkKey) != 0;
            const double time_ = game.time_;
            if (game.DrawEnvironmentArt(r, world, -5, false, taken ? 0.f : 1.f))
            {
                if (!taken)
                {
                    Position lamp = world;
                    lamp.x += .8;
                    lamp.y -= .4;
                    game.Normalize(lamp);
                    game.DrawEnvironmentArt(r, lamp, 2106, false, 1);
                }
                return;
            }
            if (kind == 0)
            {
                r.Rect(q.x - 27, q.y - 57, 9, 51, Color(.30f, .34f, .32f));
                r.Rect(q.x + 19, q.y - 57, 9, 51, Color(.25f, .29f, .28f));
                r.Rect(q.x - 27, q.y - 61, 55, 8, Color(.38f, .39f, .33f));
            }
            else if (kind == 1)
            {
                r.Rect(q.x - 4, q.y - 61, 8, 43, Color(.39f, .41f, .36f));
                r.Rect(q.x - 17, q.y - 49, 34, 6, Color(.36f, .38f, .33f));
            }
            r.Ellipse(q.x, q.y, 24, 11, Color(.08f, .11f, .11f, .8f));
            r.Polygon({{q.x - 17, q.y - 5}, {q.x, q.y - 14}, {q.x + 17, q.y - 5}, {q.x, q.y + 4}},
                      Color(.45f, .45f, .37f));
            r.Rect(q.x - 8, q.y - 24, 16, 18, Color(.33f, .36f, .33f));
            if (!taken)
            {
                // Only the HDR flame is geometry; its glow comes from post-process bloom.
                r.Ellipse(
                    q.x, q.y - 25, 5, 8 + float(std::sin(time_ * 3)) * 2, Color(3.2f, 1.9f, .65f));
            }
        }
    }

    void TelegraphActor::Draw(Game& game, Renderer& r, const Position& world) const
    {
        const auto owner = owner_.lock();
        if (!owner || owner->hp <= 0 || !owner->pending)
            return;
        for (int i = 0; i < 48; ++i)
        {
            double a = i * 6.2831853 / 48, b = (i + 1) * 6.2831853 / 48;
            auto point = [&](double angle, double radius)
            {
                Position p = world;
                p.x += std::cos(angle) * radius;
                p.y += std::sin(angle) * radius;
                return game.Project(p, r);
            };
            r.Polygon({point(a, 2.5), point(a, 2.6), point(b, 2.6), point(b, 2.5)},
                      Color(1, .25f, .2f, .7f));
        }
    }
} // namespace ash
