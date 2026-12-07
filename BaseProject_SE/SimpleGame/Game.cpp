#include "stdafx.h"
#include "Game.h"
#include "GameActors.h"
#include <windows.h>
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <functional>
#include <chrono>

namespace ash
{
    namespace
    {
        const Color Ink(.79f, .81f, .75f), Gold(.88f, .69f, .36f), Muted(.46f, .55f, .54f);

        struct Pond
        {
            double x = 0, y = 0;
            double cosine = 1, sine = 0;
            double length = 1, width = 1;
            double bend = 0;
            bool present = false;

            bool Contains(double tileX, double tileY) const
            {
                const double dx = tileX - x, dy = tileY - y;
                const double along = (dx * cosine + dy * sine) / length;
                const double across = (-dx * sine + dy * cosine) / width - bend * along * along;
                return along * along + across * across <= 1;
            }
        };

        std::string Number(std::uint64_t n)
        {
            return std::to_string(n);
        }

        std::string Nature(const Traits& t)
        {
            if (t.kindness > 0 && t.kindness >= t.courage && t.kindness >= t.curiosity)
                return "COMPASSIONATE";
            if (t.courage > 0 && t.courage >= t.curiosity)
                return "DEFIANT";
            if (t.curiosity > 0)
                return "RESTLESS EXPLORER";
            return "UNWRITTEN";
        }

        void WritePos(std::ostream& s, const Position& p)
        {
            s << p.cx << ' ' << p.cy << ' ' << p.x << ' ' << p.y << ' ';
        }

        bool ReadPos(std::istream& s, Position& p)
        {
            return bool(s >> p.cx >> p.cy >> p.x >> p.y) && p.cx >= -1000000000000LL &&
                   p.cx <= 1000000000000LL && p.cy >= -1000000000000LL && p.cy <= 1000000000000LL &&
                   std::isfinite(p.x) && std::isfinite(p.y) && p.x >= 0 && p.x < 16 && p.y >= 0 &&
                   p.y < 16;
        }

        bool ReadTraits(std::istream& s, Traits& t)
        {
            return bool(s >> t.kindness >> t.courage >> t.curiosity) && t.kindness >= 0 &&
                   t.kindness <= 1000000 && t.courage >= 0 && t.courage <= 1000000 &&
                   t.curiosity >= 0 && t.curiosity <= 1000000;
        }

        void Raise(int& value)
        {
            if (value < 1000000)
                ++value;
        }
    } // namespace

    std::string LocalDialogue::Generate(const DialogueContext& c)
    {
        if (c.relationship <= -20)
            return "당신이 한 일을 기억합니다. 거래할 생각은 없습니다.";
        if (c.topic == "rumor")
            return std::string("저는 ") + RoleName(c.npc.social.role) + "입니다. 지금은 " +
                   (c.npc.social.journey == 3 ? "성향에 맞는 마을로 이주"
                    : c.npc.social.journey    ? "마을 사이 편지 배달"
                                              : GoalName(c.npc.social.ambition)) +
                   "을 목표로 지내고 있어요. 제 생존 성향은 " +
                   TendencyName(c.npc.social.preference) + "입니다. " +
                   std::to_string(c.npc.social.level) + "레벨이고, 탐험을 " +
                   std::to_string(c.npc.social.expeditions) +
                   "번 마쳤습니다. 가져온 자재는 마을을 키우는 데 보탤 생각입니다.";
        if (c.npc.social.native && c.topic == "memory")
            return "당신이 오기 전부터 이곳에서 살았습니다. 서로 일하고 물자를 나누며 버티고 "
                   "있지요.";
        std::string line;
        if (c.topic == "memory")
        {
            const auto nature = Nature(c.npc.traits);
            if (nature == "COMPASSIONATE")
                line = "누구의 얼굴도 기억나지 않습니다. 다만 누군가를 따뜻하게 감싸 주어야 한다는 "
                       "마음이 남아 있어요.";
            else if (nature == "DEFIANT")
                line = "이 손은 맞서 싸우던 감각을 기억합니다. 내 안에 남은 두려움은 누구의 "
                       "것이었을까요?";
            else if (nature == "RESTLESS EXPLORER")
                line = "가 본 적 없는 길을 꿈꿉니다. 그 끝에는 무엇이 있을까요?";
            else
                line = "침묵 속에서 처음 숨을 쉬었습니다. 아직은 제가 누구인지 알아가는 중입니다.";
        }
        else if (c.topic == "rumor")
        {
            line = "황야 곳곳에 오래된 제단이 있습니다. 호박빛 불꽃을 따라가 보세요.";
            if (c.relics > 0)
                line = "당신이 지닌 불씨는 낯선 이에게도 온기를 줄 수 있습니다. 모든 것을 혼자 "
                       "간직할 필요는 없지요.";
        }
        else if (c.npc.trust > 0)
            line = "당신이 나누어 준 온기를 기억하겠습니다. 다시 긴 밤이 찾아와도요.";
        else
            line = "누군가의 삶이 끝나고 제가 태어났습니다. 우리는 낯선 사이일까요, 이어진 "
                   "사이일까요?";
        if (c.npc.conversations > 2)
            line += (c.npc.conversations % 2 == 0 ? " 이제 당신의 목소리가 익숙하군요."
                                                  : " 지난번 나눈 이야기를 기억합니다.");
        return line;
    }

    std::uint64_t Game::Hash(Coord x, Coord y)
    {
        std::uint64_t h = static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ULL ^
                          static_cast<std::uint64_t>(y) * 0xBF58476D1CE4E5B9ULL ^ 2026ULL;
        h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
        h = (h ^ (h >> 27)) * 0x94D049BB133111EBULL;
        return h ^ (h >> 31);
    }

    void Game::Normalize(Position& p)
    {
        const Coord x = static_cast<Coord>(std::floor(p.x / Side)),
                    y = static_cast<Coord>(std::floor(p.y / Side));
        p.cx += x;
        p.cy += y;
        p.x -= x * Side;
        p.y -= y * Side;
    }

    double Game::DX(const Position& a, const Position& b)
    {
        return double(a.cx - b.cx) * Side + a.x - b.x;
    }

    double Game::DY(const Position& a, const Position& b)
    {
        return double(a.cy - b.cy) * Side + a.y - b.y;
    }

    Game::Game(bool resume) : dialogue_(new LocalDialogue)
    {
        player_.x = 8;
        player_.y = 8;
        farming_.seed =
            static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
        // Stable Unicode save location independent of Visual Studio working directory.
        wchar_t folder[32768] = {};
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", folder, 32768);
        if (n > 0 && n < 32768)
        {
            std::wstring dir = std::wstring(folder) + L"\\2026GSE01";
            if (CreateDirectoryW(dir.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS)
                savePath_ = dir + L"\\level-one-v2.sav";
        }
        if (savePath_.empty())
        {
            loadFailed_ = true;
            message_ = "저장 폴더에 접근할 수 없어 현재 여정을 저장할 수 없습니다.";
        }
        else
        {
            message_ =
                "그림자를 처치하고 전리품을 모으세요. 제단에서 [U]로 1레벨을 올릴 수 있습니다.";
            if (resume)
                Load();
        }
        Stream();
        RestoreWalkablePosition(player_);
        InitializeSociety();
    }

    Position Game::Landmark(Key k) const
    {
        Position p;
        p.cx = k.first;
        p.cy = k.second;
        p.x = 8.5;
        p.y = 6.5;
        return p;
    }

    Position Game::Enemy() const
    {
        Position p = Landmark({player_.cx, player_.cy});
        p.x = 12;
        p.y = 10;
        return p;
    }

    int Game::Tile(const Position& p) const
    {
        auto it = chunks_.find({p.cx, p.cy});
        if (it == chunks_.end())
            return 0;
        return it->second.tiles[int(p.y) * Side + int(p.x)];
    }

    Chunk Game::GenerateChunk(Key key) const
    {
        const Coord cx = key.first, cy = key.second;
        const bool village = IsVillage(key);
        const Coord seed = static_cast<Coord>(farming_.seed & 0x7FFFFFFF);
        bool houses[Side * Side]{};
        if (village)
            for (const auto& npc : npcs_)
            {
                const auto& a = npc->social;
                if (a.health <= 0 || a.house < 0)
                    continue;
                const auto house = HousePosition(VillageKey({a.home.cx, a.home.cy}), a.house);
                if (house.cx == key.first && house.cy == key.second)
                    houses[int(house.y) * Side + int(house.x)] = true;
            }

        // Each corner has the same pond in all four adjoining chunks.
        std::array<Pond, 4> ponds{};
        if (!village)
        {
            const auto pondSeed = Hash(seed, 2);
            for (int cornerY = 0; cornerY < 2; ++cornerY)
                for (int cornerX = 0; cornerX < 2; ++cornerX)
                {
                    const auto h = Hash(cx + cornerX, cy + cornerY) ^ pondSeed;
                    if (h % 4 != 0)
                        continue;

                    Pond& pond = ponds[cornerY * 2 + cornerX];
                    pond.present = true;
                    pond.x = cornerX * Side + (int((h >> 2) % 17) - 8) * .125;
                    pond.y = cornerY * Side + (int((h >> 8) % 17) - 8) * .125;
                    constexpr double fullTurn = 6.283185307179586;
                    const double angle = ((h >> 14) % 32) * (fullTurn / 32);
                    pond.cosine = std::cos(angle);
                    pond.sine = std::sin(angle);
                    pond.length = 4.2 + ((h >> 19) % 9) * .2;
                    pond.width = 2.8 + ((h >> 23) % 8) * .2;
                    pond.bend = (int((h >> 26) % 9) - 4) * .06;
                }
        }

        Chunk ch;
        ch.tiles.resize(Side * Side);
        for (int y = 0; y < Side; ++y)
            for (int x = 0; x < Side; ++x)
            {
                const Coord worldX = cx * Side + x, worldY = cy * Side + y;
                // Connected roads and a clear central settlement/landmark area.
                const bool clear = x == 7 || x == 8 || y == 7 || y == 8 ||
                                   (x >= 5 && x <= 12 && y >= 4 && y <= 11) || village ||
                                   InterVillageRoad(worldX, worldY);
                int& tile = ch.tiles[y * Side + x];
                if (houses[y * Side + x])
                    tile = 3;
                else if (!clear)
                {
                    const Pond& pond = ponds[(y >= Side / 2) * 2 + (x >= Side / 2)];
                    const auto h = Hash(worldX, worldY) ^ Hash(seed, x + y * Side);
                    tile = pond.present && pond.Contains(x + .5, y + .5) ? 2 : (h % 6 == 0 ? 1 : 0);
                }
            }

        // A protected road or village can clip a pond down to a lone water tile.
        constexpr int dx[] = {1, -1, 0, 0};
        constexpr int dy[] = {0, 0, 1, -1};
        for (int y = 0; y < Side; ++y)
            for (int x = 0; x < Side; ++x)
            {
                int& tile = ch.tiles[y * Side + x];
                if (tile != 2)
                    continue;

                const Pond& pond = ponds[(y >= Side / 2) * 2 + (x >= Side / 2)];
                bool connected = false;
                for (int i = 0; i < 4 && !connected; ++i)
                {
                    const int nx = x + dx[i], ny = y + dy[i];
                    if (nx >= 0 && nx < Side && ny >= 0 && ny < Side)
                        connected = ch.tiles[ny * Side + nx] == 2;
                    else if (pond.Contains(nx + .5, ny + .5))
                    {
                        // Across the seam, the tile is still in this pond's corner.
                        const Key neighbor{cx + (nx == Side) - (nx < 0),
                                           cy + (ny == Side) - (ny < 0)};
                        connected = !IsVillage(neighbor) &&
                                    !InterVillageRoad(cx * Side + nx, cy * Side + ny);
                    }
                }
                if (!connected)
                    tile = 0;
            }
        RepairConnectivity(ch);
        return ch;
    }

    void Game::Stream()
    {
        for (auto it = chunks_.begin(); it != chunks_.end();)
        {
            if (std::abs(it->first.first - player_.cx) > SocietyConfig::StreamRadius ||
                std::abs(it->first.second - player_.cy) > SocietyConfig::StreamRadius)
                it = chunks_.erase(it);
            else
                ++it;
        }
        for (Coord cy = player_.cy - SocietyConfig::StreamRadius;
             cy <= player_.cy + SocietyConfig::StreamRadius;
             ++cy)
            for (Coord cx = player_.cx - SocietyConfig::StreamRadius;
                 cx <= player_.cx + SocietyConfig::StreamRadius;
                 ++cx)
            {
                Key key = {cx, cy};
                if (chunks_.count(key))
                    continue;
                Chunk ch = GenerateChunk(key);
                chunks_.emplace(key, std::move(ch));
            }
        if (visited_.insert({player_.cx, player_.cy}).second)
        {
            Raise(traits_.curiosity);
            SpawnRegion({player_.cx, player_.cy});
        }
    }

    void Game::ClearInput()
    {
        std::fill(keys_, keys_ + 256, false);
    }

    void Game::KeyUp(unsigned char k)
    {
        if (k >= 'A' && k <= 'Z')
            k += 32;
        keys_[k] = false;
    }

    void Game::KeyDown(unsigned char k)
    {
        if (farming_.pendingUpgrades > 0)
        {
            if (upgradeIntro_ <= 0 && k >= '1' && k <= '3') SelectUpgrade(k-'1');
            return;
        }
        if (k >= 'A' && k <= 'Z')
            k += 32;
        if (settingsOpen_ || (k == 27 && !newGamePrompt_ && !mapOpen_ && !journal_ && !dialogOpen_))
        {
            if (k == 27)
            {
                settingsOpen_ = !settingsOpen_;
                ClearInput();
            }
            return;
        }
        if (newGamePrompt_)
        {
            if (k == 'y')
            {
                newGamePrompt_ = false;
                NewGame();
            }
            else if (k == 'n' || k == 27)
            {
                newGamePrompt_ = false;
                ClearInput();
            }
            return;
        }
        if (k == 'n')
        {
            newGamePrompt_ = true;
            ClearInput();
            return;
        }
        if (k == 'm')
        {
            mapOpen_ = !mapOpen_;
            dialogOpen_ = journal_ = false;
            talking_ = -1;
            if (mapOpen_)
                mapCenter_ = {player_.cx, player_.cy};
            ClearInput();
            return;
        }
        if (mapOpen_)
        {
            if (k == 27)
            {
                mapOpen_ = false;
                ClearInput();
            }
            else if (k == 'w')
                --mapCenter_.second;
            else if (k == 's')
                ++mapCenter_.second;
            else if (k == 'a')
                --mapCenter_.first;
            else if (k == 'd')
                ++mapCenter_.first;
            else if (k == '+' || k == '=')
                mapRadius_ = std::max(3, mapRadius_ - 1);
            else if (k == '-')
                mapRadius_ = std::min(20, mapRadius_ + 1);
            else if (k == 'c')
                mapCenter_ = {player_.cx, player_.cy};
            mapCenter_.first =
                std::max(-1000000000000LL, std::min(1000000000000LL, mapCenter_.first));
            mapCenter_.second =
                std::max(-1000000000000LL, std::min(1000000000000LL, mapCenter_.second));
            return;
        }
        if (keys_[k])
            return;
        keys_[k] = true;
        if (k == 27)
        {
            dialogOpen_ = false;
            journal_ = false;
        }
        else if (k == 'j')
            journal_ = !journal_;
        else if (journal_ && k == ',')
            socialJournalPage_ = std::max(0, socialJournalPage_ - 1);
        else if (journal_ && k == '.')
            ++socialJournalPage_;
        else if (k == 'p')
            Save();
        else if (k == 'e')
            Interact();
        else if (dialogOpen_ && k >= '1' && k <= '3')
            Talk(k - '1');
        else if (dialogOpen_ && (k == '4' || k == '5' || k == '7'))
            CitizenAction(k - '0');
        else if (k == 'k' && !dialogOpen_ && !journal_)
            Die();
        else if (k == 'u')
            UpgradeWeapon();
        else if (k == 'v' && !dialogOpen_ && !journal_ && jumpAnim_ <= 0)
            jumpAnim_ = 1.6;
        else if (k == 't')
            autoFire_ = !autoFire_;
        else if (k == ' ')
            FireProjectile(true);
    }

    void Game::FaceToward(const Position& target)
    {
        double x = DX(target, player_), y = DY(target, player_);
        double sx = (x - y) * 32, sy = (x + y) * 16, len = std::hypot(sx, sy);
        if (len > .001)
        {
            facingX_ = float(sx / len);
            facingY_ = float(sy / len);
            // Isometric vertical motion can leave a tiny +/- horizontal rounding error.
            // Only deliberate horizontal direction changes may mirror the whole pose.
            if (facingX_ > .15f)
                facingSide_ = 1;
            else if (facingX_ < -.15f)
                facingSide_ = -1;
        }
    }

    void Game::Update(double dt)
    {
        if (farming_.pendingUpgrades > 0)
        {
            if (upgradeChoices_.empty()) BeginUpgrade();
            if (upgradeIntro_ > 0) upgradeIntro_ = std::max(0.0, std::chrono::duration<double>(upgradeDeadline_-std::chrono::steady_clock::now()).count()-10);
            else
            {
                upgradeTimer_ = std::max(0.0, std::chrono::duration<double>(upgradeDeadline_-std::chrono::steady_clock::now()).count());
                if (upgradeTimer_ <= 0) SelectUpgrade(0);
            }
            return;
        }
        if (settingsOpen_ || newGamePrompt_ || mapOpen_) return;
        diedThisFrame_ = false;
        if (!dialogOpen_ && !journal_)
            jumpAnim_ = std::max(0.0, jumpAnim_ - dt);
        time_ += dt;
        autosave_ += dt;
        interactAnim_ = std::max(0.0, interactAnim_ - dt);
        hurtAnim_ = std::max(0.0, hurtAnim_ - dt);
        SyncScene();
        if (!dialogOpen_ && !journal_)
            UpdateSociety(dt);
        scene_.Update(*this, ActorPhase::Player, dt);
        if (!dialogOpen_ && !journal_ && !diedThisFrame_)
            UpdateFarming(dt);
        SyncScene();
        if (autosave_ >= 20)
        {
            Save();
            autosave_ = 0;
        }
    }

    void Game::Die()
    {
        if (diedThisFrame_)
            return;
        diedThisFrame_ = true;
        const auto endedLife = society_.life.id;
        CreateSuccessor();
        traits_ = Traits{};
        hp_ = MaxHealth();
        player_ = Position{};
        player_.x = 8;
        player_.y = 8;
        dialogOpen_ = false;
        talking_ = -1;
        ClearInput();
        Stream();
        attackFlash_ = interactAnim_ = hurtAnim_ = enemyHurtAnim_ = walkBlend_ = walkPhase_ = 0;
        attackPending_ = false;
        damageClock_ = 0;
        enemyAttackAnim_ = 0;
        enemyAttackPending_ = false;
        projectiles_.clear();
        shotCooldown_ = 0;
        jumpAnim_ = 0;
        for (auto& enemyHandle : farming_.enemies)
        {
            auto& enemy = *enemyHandle;

            enemy.attack = 0;
            enemy.pending = false;
            enemy.cooldown = .5;
        }
        message_ = "생애 " + Number(endedLife) +
                   "이 끝났습니다. 마지막 흔적에서 새로운 잔향이 태어났습니다.";
        Save();
    }

    int Game::NearbyInteractionNpc() const
    {
        double best = 2.3;
        int target = -1;
        for (size_t i = 0; i < npcs_.size(); ++i)
        {
            if (npcs_[i]->social.health <= 0)
                continue;
            double d = std::hypot(DX(npcs_[i]->pos, player_), DY(npcs_[i]->pos, player_));
            if (d < best && ClearShot(player_, npcs_[i]->pos))
            {
                best = d;
                target = static_cast<int>(i);
            }
        }
        return target;
    }

    void Game::Interact()
    {
        if (dialogOpen_)
        {
            dialogOpen_ = false;
            return;
        }
        if (journal_ || hurtAnim_ > 0 || interactAnim_ > 0)
            return;
        talking_ = NearbyInteractionNpc();
        if (talking_ >= 0)
        {
            dialogOpen_ = true;
            Talk(0);
            return;
        }
        Key key = {player_.cx, player_.cy};
        auto p = Landmark(key);
        if (std::hypot(DX(p, player_), DY(p, player_)) < 2.5)
        {
            FaceToward(p);
            interactAnim_ = .65;
            if (collected_.insert(key).second)
            {
                ++relics_;
                Raise(traits_.curiosity);
                const auto h = Hash(key.first, key.second);
                const char* origins[] = {"잃어버린 망루", "침묵의 합창", "마지막 화로"};
                message_ = std::string("발견한 불씨: ") + origins[h % 3] + " #" +
                           Number(h % 10000) + ". 불빛이 당신의 생명을 회복시킵니다.";
            }
            else
                message_ = "제단은 고요합니다. 이곳의 불씨는 이미 거두었습니다.";
            hp_ = MaxHealth();
            Save();
            return;
        }
        message_ = "주민이나 빛나는 제단에 다가가 [E]를 누르세요.";
    }

    void Game::Talk(int topic)
    {
        if (talking_ < 0 || talking_ >= static_cast<int>(npcs_.size()))
            return;
        NPCActor& n = *npcs_[talking_];
        if (topic == 2)
        {
            if (relics_ <= 0)
            {
                speech_ = "나눌 불씨가 없습니다. 황야의 제단을 찾아보세요.";
                return;
            }
            --relics_;
            Raise(traits_.kindness);
            Raise(n.trust);
        }
        FaceToward(n.pos);
        interactAnim_ = topic == 2 ? .8 : .65;
        Raise(n.conversations);
        DialogueContext c;
        c.npc = n;
        c.relics = relics_;
        auto relationship = n.social.relations.find(0);
        c.relationship = relationship == n.social.relations.end() ? 0 : relationship->second;
        c.topic = topic == 0 ? "memory" : (topic == 1 ? "rumor" : "gift");
        speech_ = dialogue_->Generate(c);
        Save();
    }

    bool Game::Save()
    {
        if (loadFailed_)
            return false;
        if (migrateSave_)
        {
            const auto backup =
                savePath_ + L".migration-" +
                std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count()) +
                L".bak";
            if (!CopyFileW(savePath_.c_str(), backup.c_str(), TRUE))
            {
                message_ = "이전 저장 파일의 백업에 실패했습니다. 원본은 보존됩니다.";
                return false;
            }
            migrateSave_ = false;
        }
        std::wstring temp = savePath_ + L".tmp";
        std::ofstream s(temp.c_str(), std::ios::trunc);
        s << "ASH_SAVE 4\n" << std::setprecision(17);
        WritePos(s, player_);
        s << hp_ << ' ' << relics_ << ' ' << kills_ << ' ' << nextId_ << '\n';
        s << traits_.kindness << ' ' << traits_.courage << ' ' << traits_.curiosity << '\n';
        for (const auto* values : {&collected_, &visited_, &defeated_})
        {
            s << values->size() << '\n';
            for (const auto& k : *values)
                s << k.first << ' ' << k.second << '\n';
        }
        s << npcs_.size() << '\n';
        for (const auto& nHandle : npcs_)
        {
            const auto& n = *nHandle;

            s << n.id << ' ';
            WritePos(s, n.pos);
            s << n.traits.kindness << ' ' << n.traits.courage << ' ' << n.traits.curiosity << ' '
              << n.conversations << ' ' << n.trust << '\n';
        }
        SaveFarming(s);
        SaveSociety(s);
        s.flush();
        bool good = s.good();
        s.close();
        good = good && !s.fail();
        if (!good || !MoveFileExW(temp.c_str(),
                                  savePath_.c_str(),
                                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            message_ =
                "저장하지 못했습니다. 이전 파일은 보존됩니다. 폴더 접근 권한을 확인해 주세요.";
            return false;
        }
        return true;
    }

    void Game::NewGame()
    {
        if (savePath_.empty())
        {
            message_ = "저장 폴더에 접근할 수 없어 새 세계를 시작할 수 없습니다.";
            return;
        }
        if (!loadFailed_ && !Save())
            return;
        if (GetFileAttributesW(savePath_.c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            const std::wstring backup =
                savePath_ + L"." +
                std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count()) +
                L".bak";
            if (!CopyFileW(savePath_.c_str(), backup.c_str(), TRUE))
            {
                message_ = "기존 저장 파일을 백업하지 못해 새 세계 생성을 취소했습니다.";
                return;
            }
        }
        *this = Game(false);
        message_ = "새로운 여정이 시작되었습니다. 10레벨과 전투 5분을 달성하면 파수꾼이 깨어납니다.";
        Save();
    }

    void Game::Load()
    {
        if (GetFileAttributesW(savePath_.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            if (GetLastError() != ERROR_FILE_NOT_FOUND)
            {
                loadFailed_ = true;
                message_ =
                    "저장 파일에 접근할 수 없습니다. 기존 기록을 보호하기 위해 저장을 중단합니다.";
            }
            return;
        }
        std::ifstream s(savePath_.c_str());
        std::string magic;
        int version = 0;
        Position p;
        Traits t;
        int hp = 0, relics = 0, kills = 0;
        std::uint64_t next = 0;
        bool ok = bool(s >> magic >> version) && magic == "ASH_SAVE" &&
                  (version == 2 || version == 3 || version == 4) && ReadPos(s, p) &&
                  bool(s >> hp >> relics >> kills >> next) && hp > 0 && hp <= 448 && relics >= 0 &&
                  kills >= 0 && next > 0 && next < 1000000 && ReadTraits(s, t);
        std::set<Key> sets[3];
        for (auto& values : sets)
        {
            size_t count = 0;
            ok = ok && bool(s >> count) && count <= 1000000;
            if (!ok)
                break;
            for (size_t i = 0; i < count && ok; ++i)
            {
                Key k;
                ok = bool(s >> k.first >> k.second) && std::abs(k.first / 16) <= 62500000000LL &&
                     std::abs(k.second / 16) <= 62500000000LL;
                if (ok)
                    ok = values.insert(k).second;
            }
        }
        size_t count = 0;
        ok = ok && bool(s >> count) && count < 1000000 && count == next - 1;
        std::vector<std::shared_ptr<NPCActor>> people;
        for (size_t i = 0; i < count && ok; ++i)
        {
            NPCActor n;
            ok = bool(s >> n.id) && n.id == i + 1 && ReadPos(s, n.pos) && ReadTraits(s, n.traits) &&
                 bool(s >> n.conversations >> n.trust) && n.conversations >= 0 &&
                 n.conversations <= 1000000 && n.trust >= 0 && n.trust <= 1000000;
            if (ok)
                people.push_back(std::make_shared<NPCActor>(n));
        }
        ok = ok && LoadFarming(s, version);
        SocietyState social;
        if (version >= 3)
            ok = ok && LoadSociety(s, social, people);
        if (version < 4) hp = std::min(hp, MaxHealth());
        ok = ok && hp <= MaxHealth();
        s >> std::ws;
        ok = ok && s.eof();
        if (!ok)
        {
            farming_ = FarmingProgress{};
            loadFailed_ = true;
            message_ =
                "저장 기록을 읽지 못했습니다. 원본을 보존하며 이번 여정의 저장은 중단됩니다.";
            return;
        }
        player_ = p;
        traits_ = t;
        hp_ = hp;
        relics_ = relics;
        kills_ = kills;
        nextId_ = next;
        collected_ = std::move(sets[0]);
        visited_ = std::move(sets[1]);
        defeated_ = std::move(sets[2]);
        npcs_ = std::move(people);
        society_ = std::move(social);
        if (version == 2)
        {
            // Old NPCs were all echoes. Preserve them and establish historical life links.
            for (auto& n : npcs_)
            {
                n->social.home = n->pos;
                n->social.birthLife = n->id;
                LifeRecord previous;
                previous.id = n->id;
                previous.successor = n->id;
                society_.history.push_back(previous);
            }
            society_.life.id = nextId_;
            migrateSave_ = true;
        }
        socialReportTime_ = society_.time;
        message_ = "세계는 당신을 기억합니다. 멈추었던 여정을 이어갑니다.";
    }

    void Game::Draw(Renderer& r)
    {
        SyncScene();
        r.Begin();
        scene_.Draw(*this, r, player_, false);
        r.EndScene();
        scene_.Draw(*this, r, player_, true);
        DrawUpgrade(r);
        if (settingsOpen_)
            DrawSettings(r);
    }

} // namespace ash
