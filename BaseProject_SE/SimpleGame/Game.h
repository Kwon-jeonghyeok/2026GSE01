#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <vector>
#include <string>
#include <memory>
#include <iosfwd>
#include "Renderer.h"
#include "SceneGraph.h"
#include "GameActors.h"
#include <array>

namespace ash
{
    struct Chunk
    {
        std::vector<int> tiles;
    };

    struct FarmingProgress
    {
        std::uint64_t seed = 2026;
        int level = 1;
        int xp = 0;
        int shards = 0;
        int weapon = 0;
        int harvested = 0;
        bool bossSpawned = false;
        bool cleared = false;
        std::vector<std::shared_ptr<EnemyActor>> enemies;
        std::vector<std::shared_ptr<LootActor>> loot;
    };

    struct DialogueContext
    {
        NPCActor npc;
        int relics = 0;
        std::string topic;
    };

    // Replace this provider with a validated, asynchronous model adapter later.
    // Providers return text only; they have no authority to grant items or mutate the world.
    class DialogueProvider
    {
    public:
        virtual ~DialogueProvider() = default;
        virtual std::string Generate(const DialogueContext& context) = 0;
    };

    class LocalDialogue final : public DialogueProvider
    {
    public:
        std::string Generate(const DialogueContext& context) override;
    };

    class PlayerActor;
    class EnvironmentActor;
    class HUDActor;
    class TelegraphActor;

    class Game
    {
    public:
        explicit Game(bool resume = true);
        void Update(double dt);
        void Draw(Renderer& r);
        void KeyDown(unsigned char key);
        void KeyUp(unsigned char key);
        void ClearInput();
        bool Save();

        SceneGraph& Scene()
        {
            return scene_;
        }

    private:
        friend class PlayerActor;
        friend class EnvironmentActor;
        friend class HUDActor;
        friend class TelegraphActor;
        friend struct NPCActor;
        friend struct EnemyActor;
        friend struct ProjectileActor;
        friend struct LootActor;
        SceneGraph scene_;
        ActorId terrainRoot_ = 0, entityRoot_ = 0, uiRoot_ = 0;
        std::shared_ptr<PlayerActor> playerActor_;
        std::map<Key, ActorId> chunkActors_;
        std::set<ActorId> dynamicActorIds_;
        std::map<ActorId, ActorId> telegraphActors_;
        bool diedThisFrame_ = false;
        std::array<int, 625> flowDistance_{};
        void SyncScene();
        void BuildFlowField();
        void UpdatePlayer(double dt);
        void DrawHUD(Renderer& renderer);
        static const int Side = 16;
        Position player_;
        std::map<Key, Chunk> chunks_;
        std::set<Key> collected_, visited_, defeated_;
        std::vector<std::shared_ptr<NPCActor>> npcs_;
        Traits traits_;
        std::unique_ptr<DialogueProvider> dialogue_;
        bool keys_[256] = {};
        bool journal_ = false, dialogOpen_ = false, loadFailed_ = false;
        int hp_ = 100, relics_ = 0, kills_ = 0;
        std::uint64_t nextId_ = 1;
        double time_ = 0, attackFlash_ = 0, damageClock_ = 0, autosave_ = 0;
        double walkPhase_ = 0, walkBlend_ = 0, interactAnim_ = 0, hurtAnim_ = 0, enemyHurtAnim_ = 0;
        float facingX_ = 1, facingY_ = 0;
        float facingSide_ = 1; // Retain sprite orientation during nearly vertical motion.
        bool attackPending_ = false;
        double enemyAttackAnim_ = 0;
        bool enemyAttackPending_ = false;
        float enemyFacingSide_ = 1;
        double enemyHealth_ = 3;
        Key enemyKey_ = {0, 0};
        int talking_ = -1;
        std::string message_, speech_;
        std::wstring savePath_;
        FarmingProgress farming_;
        std::vector<std::shared_ptr<ProjectileActor>> projectiles_;
        double shotCooldown_ = 0;
        double levelFlash_ = 0;
        bool autoFire_ = true;
        bool newGamePrompt_ = false;
        void NewGame();
        Chunk GenerateChunk(Key key) const;
        void PursueBoss(EnemyActor& enemy, double dt);
        void SpawnRegion(Key key);
        static void RepairConnectivity(Chunk& chunk);
        void UpdateFarming(double dt);
        void FireProjectile();
        void UpgradeWeapon();
        void GainXP(int amount);
        void Defeat(EnemyActor& enemy);
        void DrawFarmingHUD(Renderer& r);
        void DrawFarmingEnemy(Renderer& r, const EnemyActor& enemy);
        bool ClearShot(const Position& from, const Position& to) const;
        int MaxHealth() const;
        int ProjectileDamage() const;
        int NextXP() const;
        double FireCooldown() const;
        void SaveFarming(std::ostream& stream) const;
        bool LoadFarming(std::istream& stream);
        static std::uint64_t Hash(Coord x, Coord y);
        static void Normalize(Position& p);
        static double DX(const Position& a, const Position& b);
        static double DY(const Position& a, const Position& b);
        Position Landmark(Key k) const;
        Position Enemy() const;
        int Tile(const Position& p) const;
        void Stream();
        void Interact();

        void FaceToward(const Position& target);
        void Die();
        void Talk(int topic);
        void Load();
        Point Project(const Position& p, const Renderer& r, float z = 0) const;
        void Tree(Renderer& r, Point p, int variant);
        void Person(Renderer& r, Point p, Color cloak, bool player, bool enemy = false);
        void House(Renderer& r, Point p);
    };
} // namespace ash
