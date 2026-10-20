#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include "Renderer.h"

namespace ash
{
    using Coord = std::int64_t;
    using Key = std::pair<Coord, Coord>;
    using ActorId = std::uint64_t;

    struct Position
    {
        Coord cx = 0, cy = 0;
        double x = 0, y = 0;
    };
    enum class ActorLayer
    {
        Ground,
        Decal,
        World,
        UI
    };
    enum class ActorPhase
    {
        Passive,
        Player,
        ProjectileActor,
        Enemy,
        LootActor
    };
    class Game;
    class SceneGraph;

    class Actor
    {
    public:
        virtual ~Actor() = default;
        Position pos;
        bool active = true;
        bool visible = true;
        bool drawable = true;
        ActorLayer layer = ActorLayer::World;
        ActorPhase phase = ActorPhase::Passive;
        std::string name;

        ActorId Id() const
        {
            return id_;
        }

        virtual void Update(Game&, double)
        {
        }

        virtual void Draw(Game&, Renderer&, const Position&) const
        {
        }

    private:
        ActorId id_ = 0;
        friend class SceneGraph;
    };
} // namespace ash
