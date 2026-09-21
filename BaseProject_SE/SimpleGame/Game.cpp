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
        std::string line;
        if (c.topic == "memory")
        {
            const auto nature = Nature(c.npc.traits);
            if (nature == "COMPASSIONATE")
                line = "I cannot remember a face. Only the need to keep someone warm.";
            else if (nature == "DEFIANT")
                line = "My hands remember resistance. I wonder whose fear I carry.";
            else if (nature == "RESTLESS EXPLORER")
                line = "I dream of roads I never walked. Do they end somewhere?";
            else
                line = "There was silence, then a breath. I am still learning who I am.";
        }
        else if (c.topic == "rumor")
        {
            line = "Every stretch of wilderness shelters an old altar. Follow its amber light.";
            if (c.relics > 0)
                line = "That ember you carry can warm a stranger. Some things need not be kept.";
        }
        else if (c.npc.trust > 0)
            line = "You shared your fire. I will remember that when the nights return.";
        else
            line = "A life ended, and I began. Does that make us strangers, or kin?";
        if (c.npc.conversations > 2)
            line += (c.npc.conversations % 2 == 0 ? " Your voice is familiar now."
                                                  : " I remember our last conversation.");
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
            message_ = "Save directory unavailable. This session cannot be saved.";
        }
        else
        {
            message_ = "Level 1: approach shades to auto-fire. Collect drops, then upgrade at an "
                       "altar [U].";
            if (resume)
                Load();
        }
        Stream();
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
        Chunk ch;
        ch.tiles.resize(Side * Side);
        for (int y = 0; y < Side; ++y)
            for (int x = 0; x < Side; ++x)
            {
                auto h = Hash(cx * Side + x, cy * Side + y) ^
                         Hash(static_cast<Coord>(farming_.seed & 0x7FFFFFFF), x + y * Side);
                // Connected roads and a clear central settlement/landmark area.
                const bool clear = x == 7 || x == 8 || y == 7 || y == 8 ||
                                   (x >= 5 && x <= 12 && y >= 4 && y <= 11);
                ch.tiles[y * Side + x] = clear ? 0 : (h % 17 == 0 ? 2 : (h % 6 == 0 ? 1 : 0));
                if (cx == 0 && cy == 0 && ((x == 5 && y == 5) || (x == 11 && y == 4)))
                    ch.tiles[y * Side + x] = 3;
            }
        RepairConnectivity(ch);
        return ch;
    }

    void Game::Stream()
    {
        for (auto it = chunks_.begin(); it != chunks_.end();)
        {
            if (std::abs(it->first.first - player_.cx) > 2 ||
                std::abs(it->first.second - player_.cy) > 2)
                it = chunks_.erase(it);
            else
                ++it;
        }
        for (Coord cy = player_.cy - 2; cy <= player_.cy + 2; ++cy)
            for (Coord cx = player_.cx - 2; cx <= player_.cx + 2; ++cx)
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
        if (k >= 'A' && k <= 'Z')
            k += 32;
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
        else if (k == 'p')
            Save();
        else if (k == 'e')
            Interact();
        else if (dialogOpen_ && k >= '1' && k <= '3')
            Talk(k - '1');
        else if (k == 'k' && !dialogOpen_)
            Die();
        else if (k == 'u')
            UpgradeWeapon();
        else if (k == 't')
            autoFire_ = !autoFire_;
        else if (k == ' ')
            FireProjectile();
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
        if (newGamePrompt_)
            return;
        diedThisFrame_ = false;
        time_ += dt;
        autosave_ += dt;
        interactAnim_ = std::max(0.0, interactAnim_ - dt);
        hurtAnim_ = std::max(0.0, hurtAnim_ - dt);
        SyncScene();
        scene_.Update(*this, ActorPhase::Passive, dt);
        scene_.Update(*this, ActorPhase::Player, dt);
        if (!dialogOpen_ && !journal_)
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
        diedThisFrame_ = true;
        NPCActor n;
        n.id = nextId_++;
        n.pos = player_;
        n.traits = traits_;
        npcs_.push_back(std::make_shared<NPCActor>(n));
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
        for (auto& enemyHandle : farming_.enemies)
        {
            auto& enemy = *enemyHandle;

            enemy.attack = 0;
            enemy.pending = false;
            enemy.cooldown = .5;
        }
        message_ = "Life " + Number(n.id) + " ended. An echo was born at your last position.";
        Save();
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
        double best = 2.3;
        talking_ = -1;
        for (size_t i = 0; i < npcs_.size(); ++i)
        {
            double d = std::hypot(DX(npcs_[i]->pos, player_), DY(npcs_[i]->pos, player_));
            if (d < best)
            {
                best = d;
                talking_ = static_cast<int>(i);
            }
        }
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
                const char* origins[] = {"the Lost Watch", "the Silent Choir", "the Last Hearth"};
                message_ = std::string("Found: Ember of ") + origins[h % 3] + " #" +
                           Number(h % 10000) + ". The light restores you.";
            }
            else
                message_ = "The altar is quiet. Its ember has already been claimed.";
            hp_ = MaxHealth();
            Save();
            return;
        }
        message_ = "Move closer to an amber altar or an echo, then press E.";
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
                speech_ = "You have no ember to share. Search an amber altar in the wilderness.";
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
        c.topic = topic == 0 ? "memory" : (topic == 1 ? "rumor" : "gift");
        speech_ = dialogue_->Generate(c);
        Save();
    }

    bool Game::Save()
    {
        if (loadFailed_)
            return false;
        std::wstring temp = savePath_ + L".tmp";
        std::ofstream s(temp.c_str(), std::ios::trunc);
        s << "ASH_SAVE 2\n" << std::setprecision(17);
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
        s.flush();
        bool good = s.good();
        s.close();
        good = good && !s.fail();
        if (!good || !MoveFileExW(temp.c_str(),
                                  savePath_.c_str(),
                                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            message_ = "Save failed. Your previous save was preserved. Check folder permissions.";
            return false;
        }
        return true;
    }

    void Game::NewGame()
    {
        if (savePath_.empty())
        {
            message_ = "New game unavailable: save directory is missing.";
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
                message_ = "New game cancelled: could not back up the previous save.";
                return;
            }
        }
        *this = Game(false);
        message_ = "New world started. Reach level 5 to awaken the boss at the center.";
        Save();
    }

    void Game::Load()
    {
        if (GetFileAttributesW(savePath_.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            if (GetLastError() != ERROR_FILE_NOT_FOUND)
            {
                loadFailed_ = true;
                message_ = "Cannot access save. Saving disabled to protect existing data.";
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
        bool ok = bool(s >> magic >> version) && magic == "ASH_SAVE" && version == 2 &&
                  ReadPos(s, p) && bool(s >> hp >> relics >> kills >> next) && hp > 0 &&
                  hp <= 448 && relics >= 0 && kills >= 0 && next > 0 && next < 1000000 &&
                  ReadTraits(s, t);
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
        ok = ok && LoadFarming(s);
        ok = ok && hp <= MaxHealth();
        s >> std::ws;
        ok = ok && s.eof();
        if (!ok)
        {
            farming_ = FarmingProgress{};
            loadFailed_ = true;
            message_ = "Save unreadable: original preserved; saving disabled for this session.";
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
        message_ = "Your world remembers. Journey resumed.";
    }

    void Game::Draw(Renderer& r)
    {
        SyncScene();
        r.Begin();
        scene_.Draw(*this, r, player_, false);
        r.EndScene();
        scene_.Draw(*this, r, player_, true);
    }

} // namespace ash
