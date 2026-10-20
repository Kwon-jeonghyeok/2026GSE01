#include "stdafx.h"
#include "SceneGraph.h"
#include <algorithm>
#include <cmath>

namespace ash
{
    ActorId SceneGraph::Add(const std::shared_ptr<Actor>& actor, ActorId parent)
    {
        if (!actor || (parent && !Contains(parent)))
            return 0;
        if (actor->id_ && Contains(actor->id_) && Find(actor->id_) == actor)
            return actor->id_;
        actor->id_ = nextId_++;
        nodes_.emplace(actor->id_, Node{actor, parent});
        return actor->id_;
    }

    bool SceneGraph::Contains(ActorId id) const
    {
        return nodes_.count(id) != 0;
    }

    std::shared_ptr<Actor> SceneGraph::Find(ActorId id) const
    {
        auto it = nodes_.find(id);
        return it == nodes_.end() ? nullptr : it->second.actor;
    }

    bool SceneGraph::Reparent(ActorId id, ActorId parent)
    {
        if (!Contains(id) || (parent && !Contains(parent)))
            return false;
        for (ActorId cursor = parent; cursor; cursor = nodes_.at(cursor).parent)
            if (cursor == id)
                return false;
        nodes_.at(id).parent = parent;
        return true;
    }

    void SceneGraph::Remove(ActorId id)
    {
        if (!Contains(id))
            return;
        std::vector<ActorId> removed;
        for (const auto& entry : nodes_)
        {
            for (ActorId cursor = entry.first; cursor; cursor = nodes_.at(cursor).parent)
            {
                if (cursor == id)
                {
                    removed.push_back(entry.first);
                    break;
                }
            }
        }
        for (auto child : removed)
            nodes_.erase(child);
    }

    bool SceneGraph::Enabled(ActorId id, bool rendering) const
    {
        while (id)
        {
            auto it = nodes_.find(id);
            if (it == nodes_.end() || !it->second.actor->active ||
                (rendering && !it->second.actor->visible))
                return false;
            id = it->second.parent;
        }
        return true;
    }

    Position SceneGraph::WorldPosition(ActorId id) const
    {
        Position p;
        while (id)
        {
            const auto& node = nodes_.at(id);
            p.cx += node.actor->pos.cx;
            p.cy += node.actor->pos.cy;
            p.x += node.actor->pos.x;
            p.y += node.actor->pos.y;
            id = node.parent;
        }
        Coord x = static_cast<Coord>(std::floor(p.x / 16)),
              y = static_cast<Coord>(std::floor(p.y / 16));
        p.cx += x;
        p.cy += y;
        p.x -= x * 16;
        p.y -= y * 16;
        return p;
    }

    void SceneGraph::Update(Game& game, ActorPhase phase, double dt)
    {
        // Snapshot ownership permits spawn/removal during callbacks without iterator invalidation.
        std::vector<std::pair<ActorId, std::shared_ptr<Actor>>> snapshot;
        for (const auto& node : nodes_)
            if (node.second.actor->phase == phase)
                snapshot.push_back({node.first, node.second.actor});
        for (const auto& node : snapshot)
            if (Enabled(node.first, false))
                node.second->Update(game, dt);
    }

    void SceneGraph::Draw(Game& game, Renderer& r, const Position& camera, bool ui)
    {
        struct Entry
        {
            std::shared_ptr<Actor> actor;
            Position world;
            double depth;
        };

        std::vector<Entry> entries;
        for (const auto& node : nodes_)
        {
            const auto& actor = node.second.actor;
            if (!actor->drawable || !Enabled(node.first, true) ||
                (actor->layer == ActorLayer::UI) != ui)
                continue;
            Position p = WorldPosition(node.first);
            double x = double(p.cx - camera.cx) * 16 + p.x - camera.x,
                   y = double(p.cy - camera.cy) * 16 + p.y - camera.y;
            if (!ui)
            {
                double sx = r.Width() * .5 + (x - y) * 32, sy = r.Height() * .49 + (x + y) * 16;
                if (sx < -160 || sx > r.Width() + 160 || sy < -100 || sy > r.Height() + 180)
                    continue;
            }
            entries.push_back({actor, p, x + y});
        }
        std::stable_sort(entries.begin(),
                         entries.end(),
                         [](const Entry& a, const Entry& b)
                         {
                             if (a.actor->layer != b.actor->layer)
                                 return a.actor->layer < b.actor->layer;
                             return a.depth < b.depth;
                         });
        for (const auto& entry : entries)
            entry.actor->Draw(game, r, entry.world);
    }
} // namespace ash
