#pragma once
#include "Actor.h"
#include <map>
#include <memory>
#include <vector>

namespace ash
{
    class SceneGraph
    {
    public:
        ActorId Add(const std::shared_ptr<Actor>& actor, ActorId parent = 0);
        bool Reparent(ActorId id, ActorId parent);
        void Remove(ActorId id);
        bool Contains(ActorId id) const;

        bool IsActive(ActorId id) const
        {
            return Contains(id) && Enabled(id, false);
        }

        std::shared_ptr<Actor> Find(ActorId id) const;
        Position WorldPosition(ActorId id) const;
        void Update(Game& game, ActorPhase phase, double dt);
        void Draw(Game& game, Renderer& renderer, const Position& camera, bool ui);

    private:
        struct Node
        {
            std::shared_ptr<Actor> actor;
            ActorId parent = 0;
        };

        std::map<ActorId, Node> nodes_;
        ActorId nextId_ = 1;
        bool Enabled(ActorId id, bool rendering) const;
    };
} // namespace ash
