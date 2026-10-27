#include "stdafx.h"
#include "Game.h"
#include "ArtLibrary.h"
#include <cmath>

namespace ash
{
    namespace
    {
        art::Request RequestFor(const Position& world,
                                Point screen,
                                double depth,
                                double time,
                                std::uint64_t seed,
                                std::uint64_t id,
                                art::AssetKind kind)
        {
            art::Request request;
            request.kind = kind;
            request.appearance = (id ^ seed) * 0x9e3779b97f4a7c15ULL;
            request.identity =
                request.appearance ^ (std::uint64_t(kind) + 1) * 0xbf58476d1ce4e5b9ULL;
            request.screenX = screen.x;
            request.screenY = screen.y;
            request.depth = float(depth);
            request.cx = world.cx;
            request.cy = world.cy;
            request.x = world.x;
            request.y = world.y;
            request.time = time;
            return request;
        }

        void Face(art::Request& request, double x, double y)
        {
            const double length = std::hypot(x, y);
            if (length > .00001)
            {
                request.faceX = float(x / length);
                request.faceY = float(y / length);
            }
        }
    } // namespace

    bool Game::DrawPlayerArt(Renderer& r, const Position& world)
    {
        auto request = RequestFor(world,
                                  Project(world, r),
                                  DX(world, player_) + DY(world, player_),
                                  society_.time,
                                  farming_.seed,
                                  1,
                                  art::AssetKind::Player);
        Face(request, facingX_ / 64.0 + facingY_ / 32.0, facingY_ / 32.0 - facingX_ / 64.0);
        if (jumpAnim_ > 0)
            request.clip = "Jump_Full";
        request.attack = attackFlash_ > 0 ? float(1 - attackFlash_ / .42) : -1;
        request.hurt = float(hurtAnim_ / .38);
        request.health = float(hp_);
        request.interact =
            interactAnim_ > 0 ? float(std::sin((1 - interactAnim_ / .8) * 3.14159265)) : 0;
        if (!r.DrawArt(request))
            return false;
        const auto p = Project(world, r);
        r.Ellipse(p.x, p.y + 2, 12, 5, Color(0, 0, 0, .3f));
        return true;
    }

    bool Game::DrawCitizenArt(Renderer& r, const NPCActor& npc, const Position& world)
    {
        auto request = RequestFor(world,
                                  Project(world, r),
                                  DX(world, player_) + DY(world, player_),
                                  society_.time,
                                  farming_.seed,
                                  npc.id,
                                  art::AssetKind::Citizen);
        const auto& a = npc.social;
        request.role = int(a.role);
        request.health = float(a.health);
        if (a.hasGoal)
            Face(request, DX(a.goal, world), DY(a.goal, world));
        else
            Face(request, 1, 1);
        if (dialogOpen_ && talking_ >= 0 && npcs_[talking_]->id == npc.id)
            Face(request, DX(player_, world), DY(player_, world));
        if (a.action == SocialAction::Fight && a.cooldown > 0)
            request.attack = float(1 - a.cooldown / SocietyConfig::ActionSeconds);
        if (a.action == SocialAction::Trade || a.action == SocialAction::Work ||
            a.action == SocialAction::Build || a.action == SocialAction::Eat)
            request.interact = float(.3 + .2 * std::sin(society_.time * 4 + npc.id));
        if (a.action == SocialAction::Train)
            request.attack = float(std::fmod(society_.time + npc.id * .1, 1.2) / 1.2);
        if (!r.DrawArt(request))
            return false;
        const auto p = Project(world, r);
        r.Ellipse(p.x, p.y + 2, 11, 5, Color(0, 0, 0, .25f));
        return true;
    }

    bool Game::DrawMonsterArt(Renderer& r, const EnemyActor& enemy, const Position& world)
    {
        auto request = RequestFor(world,
                                  Project(world, r),
                                  DX(world, player_) + DY(world, player_),
                                  society_.time,
                                  farming_.seed,
                                  enemy.worldId,
                                  art::AssetKind::Monster);
        request.part = enemy.boss ? 1 : 0;
        request.health = float(enemy.hp);
        request.hurt = float(enemy.hurt / .25);
        Face(request, enemy.facing, -enemy.facing);
        if (enemy.attack > 0)
        {
            Face(request, DX(enemy.aim, world), DY(enemy.aim, world));
            request.attack = float(1 - enemy.attack / (enemy.boss ? 1.45 : .75));
        }
        if (!r.DrawArt(request))
            return false;
        const auto p = Project(world, r);
        r.Ellipse(p.x, p.y + 2, enemy.boss ? 22.f : 12.f, 6, Color(0, 0, 0, .3f));
        return true;
    }

    bool Game::DrawEnvironmentArt(
        Renderer& r, const Position& world, int part, bool wildlife, float emission)
    {
        const auto seed = Hash(world.cx * 16 + Coord(std::floor(world.x)),
                               world.cy * 16 + Coord(std::floor(world.y)));
        auto request =
            RequestFor(world,
                       Project(world, r),
                       DX(world, player_) + DY(world, player_),
                       society_.time,
                       farming_.seed,
                       seed,
                       wildlife ? art::AssetKind::Wildlife : art::AssetKind::Environment);
        request.part = part;
        request.emission = emission;
        return r.DrawArt(request);
    }
} // namespace ash
