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
#include <fstream>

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
        int weapon = 0; // Legacy altar purchase count.
        std::array<int, 7> upgrades{};
        int pendingUpgrades = 0;
        double combatTime = 0;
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
        int relationship = 0;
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
        bool SettingsOpen() const { return settingsOpen_; }
        void ClickSettings(float x, float y, int width, int height, bool& quit);
        void KeyDown(unsigned char key);
        void KeyUp(unsigned char key);
        void ClearInput();
        bool Save();
        std::string MonitoringJSON(std::uint64_t sequence,
                                   double fps,
                                   double frameMs,
                                   std::uint64_t drawCalls) const;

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
        SocietyState society_;
        int socialJournalPage_ = 0;
        bool migrateSave_ = false;
        std::shared_ptr<std::ofstream> socialLog_;
        std::wstring socialLogBase_;
        unsigned socialLogPart_ = 0;
        std::uint64_t socialDecisions_ = 0, socialPaths_ = 0;
        double socialCpuMs_ = 0, socialReportTime_ = 0;
        void InitializeSociety();
        bool IsVillage(Key key) const;
        static std::array<Key, 7> VillageCenters();
        Key VillageKey(Key chunk) const;
        Key NearestVillage(const Position& from) const;
        Position HousePosition(Key village, int slot, bool door = false) const;
        int FreeHouse(Key village, std::uint64_t ignore = 0) const;
        void InitializeSettlements();
        void RefreshVillage(Key village);
        void FlushVillageChanges();
        std::set<Key> dirtyVillages_;
        bool InterVillageRoad(Coord x, Coord y) const;
        void UpdateSettlementNetwork(double dt);
        unsigned journeyPlansThisFrame_ = 0;
        bool UpdateCitizenJourney(NPCActor& npc, double dt);
        bool TryStartMigration(NPCActor& npc);
        bool BuildJourneyPath(NPCActor& npc, const Position& destination);
        VillageReport ObserveVillage(Key key) const;
        void ReceiveReports(NPCActor& npc, const std::map<Key, VillageReport>& reports);
        void DeliverReports(Key village,
                            const std::map<Key, VillageReport>& reports,
                            const char* source);
        void SaveSettlements(std::ostream& out) const;
        bool LoadSettlements(std::istream& in,
                             SocietyState& state,
                             std::vector<std::shared_ptr<NPCActor>>& people);
        std::string VillageName(Key key) const;
        void PopulateVillage(Key key);
        Position VillageHome(const Position& from) const;
        void DrawWorldMap(Renderer& renderer);
        void DrawMapRegion(Renderer& renderer, Key key, float x, float y, float size);
        std::map<Key, Chunk> mapTerrainCache_;
        bool RestoreWalkablePosition(Position& position);
        bool mapOpen_ = false;
        Key mapCenter_{};
        int mapRadius_ = 12;
        void UpdateSociety(double dt);
        void UpdateCitizen(NPCActor& npc, double dt);
        bool PursueCitizenGoal(NPCActor& npc);
        void GainCitizenExperience(NPCActor& npc, int amount);
        int VillageLevel(Key key) const;
        void MoveCitizen(NPCActor& npc, double dt);
        void SetSocialAction(NPCActor& npc, SocialAction action);
        NPCActor* Citizen(std::uint64_t id);
        void SocialEventLog(const std::string& text,
                            std::uint64_t actor,
                            std::uint64_t target,
                            const Position& pos);
        void WriteSocialLog(const std::string& text);
        void EvaluateLife(const char* event, std::uint64_t target, const Position& pos);
        void CreateSuccessor();
        void CitizenAction(int action);
        void AttackCitizen(NPCActor& npc, int damage);
        bool TradeFood(NPCActor* buyer, NPCActor* seller);
        void ChangeRelation(NPCActor& npc, std::uint64_t other, int delta);
        void DamageCitizen(NPCActor& npc,
                           std::uint64_t attacker,
                           int damage,
                           const char* cause = "assault");
        void DrawSocietyHUD(Renderer& r);
        void SaveSociety(std::ostream& s) const;
        bool LoadSociety(std::istream& s,
                         SocietyState& state,
                         std::vector<std::shared_ptr<NPCActor>>& people);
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
        std::vector<int> upgradeChoices_;
        double upgradeIntro_ = 0, upgradeTimer_ = 10;
        std::chrono::steady_clock::time_point upgradeDeadline_;
        double dashTime_ = 0, dashCooldown_ = 0, spawnTimer_ = 0;
        unsigned shotSerial_ = 0;
        void BeginUpgrade();
        void SelectUpgrade(int index);
        void DrawUpgrade(Renderer& r);
        double jumpAnim_ = 0;
        bool autoFire_ = true;
        bool settingsOpen_ = false;
        void DrawSettings(Renderer& r);
        bool newGamePrompt_ = false;
        void NewGame();
        Chunk GenerateChunk(Key key) const;
        void PursueBoss(EnemyActor& enemy, double dt);
        void SpawnRegion(Key key);
        static void RepairConnectivity(Chunk& chunk);
        void UpdateFarming(double dt);
        void FireProjectile(bool manual = false);
        void UpgradeWeapon();
        void GainXP(int amount);
        void Defeat(EnemyActor& enemy, bool playerCredit = true);
        void DrawFarmingHUD(Renderer& r);
        void DrawFarmingEnemy(Renderer& r, const EnemyActor& enemy);
        bool ClearShot(const Position& from, const Position& to) const;
        int MaxHealth() const;
        int ProjectileDamage() const;
        int NextXP() const;
        double FireCooldown() const;
        void SaveFarming(std::ostream& stream) const;
        bool LoadFarming(std::istream& stream, int version);
        static std::uint64_t Hash(Coord x, Coord y);
        static void Normalize(Position& p);
        static double DX(const Position& a, const Position& b);
        static double DY(const Position& a, const Position& b);
        Position Landmark(Key k) const;
        Position Enemy() const;
        int Tile(const Position& p) const;
        void Stream();
        int NearbyInteractionNpc() const;
        void Interact();

        void FaceToward(const Position& target);
        void Die();
        void Talk(int topic);
        void Load();
        Point Project(const Position& p, const Renderer& r, float z = 0) const;
        bool DrawPlayerArt(Renderer& r, const Position& world);
        bool DrawCitizenArt(Renderer& r, const NPCActor& npc, const Position& world);
        bool DrawMonsterArt(Renderer& r, const EnemyActor& enemy, const Position& world);
        bool DrawEnvironmentArt(Renderer& r,
                                const Position& world,
                                int part,
                                bool wildlife = false,
                                float emission = 1);
        void Tree(Renderer& r, Point p, int variant);
        void Person(Renderer& r, Point p, Color cloak, bool player, bool enemy = false);
        void House(Renderer& r, Point p);
    };
} // namespace ash
