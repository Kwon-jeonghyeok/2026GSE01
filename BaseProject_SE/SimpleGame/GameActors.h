#pragma once
#include "Actor.h"
#include "Society.h"
#include <memory>

namespace ash
{
    struct Traits
    {
        int kindness = 0, courage = 0, curiosity = 0;
    };

    struct NPCActor : public Actor
    {
        std::uint64_t id = 0;
        Traits traits;
        int conversations = 0, trust = 0;
        SocialNPC social;
        void Update(Game& game, double dt) override;
        void Draw(Game& game, Renderer& renderer, const Position& world) const override;
    };

    struct EnemyActor : public Actor
    {
        Position aim;
        int hp = 24;
        bool boss = false;
        bool defeatRecorded = false;
        std::uint64_t worldId = 0;
        double attack = 0;
        double hurt = 0;
        double cooldown = 0;
        bool pending = false;
        float facing = 1;
        Position navigationTarget;
        bool hasNavigationTarget = false;
        void UpdateBoss(Game& game, double dt);
        void Draw(Game& game, Renderer& renderer, const Position& world) const override;
        void Update(Game& game, double dt) override;
    };

    struct ProjectileActor : public Actor
    {
        double vx = 0;
        double vy = 0;
        double remaining = 8;
        int damage = 10;
        bool manual = false;
        void Draw(Game& game, Renderer& renderer, const Position& world) const override;
        void Update(Game& game, double dt) override;
    };

    enum class LootKind
    {
        Soul,
        Shard,
        Health
    };

    struct LootActor : public Actor
    {
        LootKind kind = LootKind::Soul;
        int amount = 1;
        void Draw(Game& game, Renderer& renderer, const Position& world) const override;
        void Update(Game& game, double dt) override;
    };

    class PlayerActor final : public Actor
    {
    public:
        PlayerActor()
        {
            name = "Player";
            phase = ActorPhase::Player;
        }

        void Update(Game& game, double dt) override;
        void Draw(Game& game, Renderer& r, const Position& world) const override;
    };
    enum class EnvironmentKind
    {
        Ground,
        Tree,
        Altar,
        House,
        Prop,
        Wildlife
    };

    class EnvironmentActor final : public Actor
    {
    public:
        EnvironmentKind kind = EnvironmentKind::Ground;
        Key chunkKey{};
        std::uint64_t owner = 0;
        int tile = 0;
        int variant = 0;
        int assetPart = 0;
        bool road = false;
        bool grass = false;
        float shade = 0;
        void Draw(Game& game, Renderer& r, const Position& world) const override;
    };

    class HUDActor final : public Actor
    {
    public:
        HUDActor()
        {
            name = "HUD";
            layer = ActorLayer::UI;
        }

        void Draw(Game& game, Renderer& r, const Position& world) const override;
    };

    class TelegraphActor final : public Actor
    {
    public:
        explicit TelegraphActor(const std::shared_ptr<EnemyActor>& owner) : owner_(owner)
        {
            name = "BossTelegraph";
            layer = ActorLayer::Decal;
        }

        void Draw(Game& game, Renderer& r, const Position& world) const override;

    private:
        std::weak_ptr<EnemyActor> owner_;
    };
} // namespace ash
