#include "stdafx.h"
#include "Game.h"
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
        time_ += dt;
        autosave_ += dt;
        interactAnim_ = std::max(0.0, interactAnim_ - dt);
        hurtAnim_ = std::max(0.0, hurtAnim_ - dt);
        enemyHurtAnim_ = std::max(0.0, enemyHurtAnim_ - dt);
        const Position before = player_;
        if (!dialogOpen_ && !journal_)
        {
            attackFlash_ = std::max(0.0, attackFlash_ - dt);
            // Inverse isometric axes: W moves up the screen, D moves right.
            double sx = double(keys_['d']) - double(keys_['a']),
                   sy = double(keys_['s']) - double(keys_['w']);
            double vx = (sx + sy) * .70710678, vy = (sy - sx) * .70710678, len = std::hypot(vx, vy);
            if (len > 0 && hurtAnim_ <= .15 && interactAnim_ <= 0)
            {
                vx /= len;
                vy /= len;
                Position p = player_;
                p.x += vx * dt * 3.3;
                Normalize(p);
                if (std::abs(p.cx) < 1000000000000LL && Tile(p) == 0)
                    player_ = p;
                p = player_;
                p.y += vy * dt * 3.3;
                Normalize(p);
                if (std::abs(p.cy) < 1000000000000LL && Tile(p) == 0)
                    player_ = p;
                Stream();
            }
            UpdateFarming(dt);
        }
        const double moved = std::hypot(DX(player_, before), DY(player_, before));
        const bool walking = moved > .00001 && moved < 1.0;
        if (walking)
        {
            walkPhase_ += moved * 8.0;
            FaceToward(Position{before.cx,
                                before.cy,
                                before.x + 2 * DX(player_, before),
                                before.y + 2 * DY(player_, before)});
        }
        const double desired = walking ? 1.0 : 0.0;
        walkBlend_ += (desired - walkBlend_) * std::min(1.0, dt * 16.0);
        if (autosave_ >= 20)
        {
            Save();
            autosave_ = 0;
        }
    }

    void Game::Die()
    {
        NPC n;
        n.id = nextId_++;
        n.pos = player_;
        n.traits = traits_;
        npcs_.push_back(n);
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
        for (auto& enemy : farming_.enemies)
        {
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
            double d = std::hypot(DX(npcs_[i].pos, player_), DY(npcs_[i].pos, player_));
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
        NPC& n = npcs_[talking_];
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
        for (const auto& n : npcs_)
        {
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
        std::vector<NPC> people;
        for (size_t i = 0; i < count && ok; ++i)
        {
            NPC n;
            ok = bool(s >> n.id) && n.id == i + 1 && ReadPos(s, n.pos) && ReadTraits(s, n.traits) &&
                 bool(s >> n.conversations >> n.trust) && n.conversations >= 0 &&
                 n.conversations <= 1000000 && n.trust >= 0 && n.trust <= 1000000;
            if (ok)
                people.push_back(n);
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

    Point Game::Project(const Position& p, const Renderer& r, float z) const
    {
        double x = DX(p, player_), y = DY(p, player_);
        return {float(r.Width() * .5 + (x - y) * 32), float(r.Height() * .49 + (x + y) * 16 - z)};
    }

    void Game::Tree(Renderer& r, Point p, int v)
    {
        r.Ellipse(p.x + 10, p.y + 3, 24, 9, Color(0, 0, 0, .23f));
        r.Rect(p.x - 3, p.y - 32, 6, 34, Color(.20f, .17f, .13f));
        for (int i = 0; i < 3; ++i)
        {
            float w = 25.f - i * 5, y = p.y - i * 15;
            r.Polygon({{p.x - w, y - 14}, {p.x, y - 58 - v * 3}, {p.x + w, y - 14}},
                      Color(.10f + i * .014f, .19f + i * .016f, .17f + i * .013f));
            r.Polygon({{p.x, y - 58 - v * 3}, {p.x + w, y - 14}, {p.x + 2, y - 19}},
                      Color(.15f, .25f, .21f));
        }
    }

    void Game::Person(Renderer& r, Point p, Color cloak, bool player, bool enemy)
    {
        const float side = player ? facingSide_ : (enemy ? enemyFacingSide_ : 1.f);
        const float gait = player ? float(std::sin(walkPhase_) * walkBlend_) : 0;
        const float hurt = float(player ? hurtAnim_ : (enemy ? enemyHurtAnim_ : 0));
        const float reach = player && interactAnim_ > 0
                                ? float(std::sin((1.0 - interactAnim_ / .8) * 3.14159265))
                                : 0;
        const float attack =
            player && attackFlash_ > 0
                ? float(1.0 - attackFlash_ / .42)
                : (enemy && enemyAttackAnim_ > 0 ? float(1.0 - enemyAttackAnim_ / .75) : -1);
        const float recoil = hurt > 0 ? float(std::sin(hurt * 32) * hurt * 13) : 0;
        const float bob =
            player ? -std::abs(gait) * 2.f : float(std::sin(time_ * 2.2 + p.x * .01) * .6);
        // Screen-space pose offsets never alter collision, camera, or saved positions.
        const float lean =
            recoil + side * (reach * 3 + (attack >= 0 ? std::sin(attack * 3.14159265f) * 3 : 0));
        r.Ellipse(p.x, p.y + 2, 12, 5, Color(0, 0, 0, .4f));
        auto point = [&](float x, float y) -> Point
        {
            return {p.x + side * x + lean * (-y / 40.f), p.y + y + bob};
        };
        auto poly = [&](std::vector<Point> vertices, Color c)
        {
            for (auto& v : vertices)
                v = point(v.x, v.y);
            r.Polygon(vertices, c);
        };
        auto limb = [&](float x1, float y1, float x2, float y2, float width, Color c)
        {
            float dx = x2 - x1, dy = y2 - y1, len = std::sqrt(dx * dx + dy * dy);
            if (len < .001f)
                return;
            float nx = -dy / len * width * .5f, ny = dx / len * width * .5f;
            poly({{x1 + nx, y1 + ny}, {x2 + nx, y2 + ny}, {x2 - nx, y2 - ny}, {x1 - nx, y1 - ny}},
                 c);
        };
        if (hurt > 0)
        {
            float flash = .45f + .35f * float(std::abs(std::sin(hurt * 45)));
            cloak = Color(cloak.r * (1 - flash) + flash,
                          cloak.g * (1 - flash) + flash * .4f,
                          cloak.b * (1 - flash) + flash * .35f);
        }
        const Color boot(.10f, .11f, .12f), skin(.65f, .55f, .41f);
        limb(-4, -12, -5 + gait * 3, -1 - std::max(0.f, gait) * 3, 4, boot);
        limb(4, -12, 5 - gait * 3, -1 - std::max(0.f, -gait) * 3, 4, boot);
        limb(-6, -28, -10 - gait * 3, -17 + gait * 2, 4, cloak);
        poly({{-6, -30}, {6, -30}, {11 + gait * 2, -7}, {-11 + gait * 2, -7}}, cloak);
        Point head = point(0, -33);
        r.Ellipse(head.x, head.y, 7, 8, skin);
        poly({{-8, -34}, {0, -44}, {8, -34}}, cloak);
        // Preserve facing while stationary; upward travel shifts the visible face toward the hood.
        float faceY = player && facingY_ < -.3f ? -36.f : -34.f;
        poly({{-1, faceY}, {6, faceY}, {6, faceY + 3}, {-1, faceY + 3}}, boot);
        float handX = 11 - gait * 3 + reach * 9, handY = -19 + gait * 2 - reach * 9;
        if (player && attack >= 0)
        {
            float cast = std::sin(attack * 3.14159265f);
            handX = 12 + cast * 8;
            handY = -25 - cast * 3;
            limb(6, -28, handX, handY, 4, cloak);
            limb(handX, handY, handX + 12, handY - 8, 3, Gold);
            Point tip = point(handX + 12, handY - 8);
            r.Ellipse(tip.x, tip.y, 3, 3, Color(2.f, 1.2f, .5f));
        }
        else if (attack >= 0)
        {
            // 0-.33 anticipation, .33-.67 slash, .67-1 recovery.
            float angle;
            if (attack < .33f)
                angle = -.6f - attack / .33f * 1.7f;
            else if (attack < .67f)
                angle = -2.3f + (attack - .33f) / .34f * 3.0f;
            else
                angle = .7f - (attack - .67f) / .33f * 1.3f;
            handX = 8 + std::cos(angle) * 10;
            handY = -25 + std::sin(angle) * 10;
            limb(6, -28, handX, handY, 5, cloak);
            limb(handX,
                 handY,
                 handX + std::cos(angle) * 23,
                 handY + std::sin(angle) * 23,
                 3,
                 enemy ? Color(.72f, .32f, .38f) : Color(.82f, .87f, .84f));
            limb(handX - std::sin(angle) * 4,
                 handY + std::cos(angle) * 4,
                 handX + std::sin(angle) * 4,
                 handY - std::cos(angle) * 4,
                 2,
                 Gold);
            if (attack >= .33f && attack < .75f)
            {
                // Short fading arc following the blade, instead of an expanding attack disc.
                for (int i = 0; i < 10; ++i)
                {
                    float a = angle - i * .09f, b = a - .09f;
                    poly({{8 + std::cos(a) * 30, -25 + std::sin(a) * 30},
                          {8 + std::cos(a) * 34, -25 + std::sin(a) * 34},
                          {8 + std::cos(b) * 34, -25 + std::sin(b) * 34},
                          {8 + std::cos(b) * 30, -25 + std::sin(b) * 30}},
                         enemy ? Color(.85f, .26f, .32f, (1 - i / 10.f) * .55f)
                               : Color(.95f, .83f, .57f, (1 - i / 10.f) * .55f));
                }
            }
        }
        else
            limb(6, -28, handX, handY, 4, cloak);
        Point hand = point(handX, handY);
        r.Ellipse(hand.x, hand.y, 2.5f, 2.5f, skin);
        if (player)
        {
            // The lantern follows the free hand and still emits through HDR bloom.
            float lx = -11 - gait * 3, ly = -18 + gait * 2;
            limb(lx, ly, lx, ly + 11, 2, Gold);
            Point light = point(lx, ly + 12);
            r.Ellipse(light.x, light.y, 3, 5, Color(2.8f, 1.55f, .55f));
        }
    }

    void Game::House(Renderer& r, Point p)
    {
        r.Ellipse(p.x + 12, p.y, 70, 23, Color(0, 0, 0, .25f));
        r.Polygon({{p.x - 45, p.y - 18}, {p.x, p.y + 6}, {p.x, p.y - 43}, {p.x - 45, p.y - 66}},
                  Color(.36f, .34f, .29f));
        r.Polygon({{p.x, p.y + 6}, {p.x + 47, p.y - 19}, {p.x + 47, p.y - 68}, {p.x, p.y - 43}},
                  Color(.25f, .27f, .26f));
        r.Polygon(
            {{p.x - 54, p.y - 64}, {p.x - 6, p.y - 99}, {p.x + 53, p.y - 68}, {p.x, p.y - 38}},
            Color(.25f, .19f, .18f));
        r.Polygon({{p.x - 6, p.y - 99}, {p.x + 7, p.y - 64}, {p.x + 53, p.y - 68}},
                  Color(.34f, .24f, .20f));
        r.Rect(p.x - 31, p.y - 39, 10, 15, Color(1.8f, 1.15f, .48f));
        r.Rect(p.x + 16, p.y - 33, 12, 25, Color(.11f, .13f, .13f));
    }

    void Game::Draw(Renderer& r)
    {
        r.Begin();

        struct Object
        {
            double depth;
            std::function<void()> draw;
        };

        std::vector<Object> objects;
        auto enqueue = [&](const Position& p, std::function<void()> fn)
        {
            objects.push_back({DX(p, player_) + DY(p, player_), fn});
        };
        for (const auto& entry : chunks_)
        {
            for (int y = 0; y < Side; ++y)
                for (int x = 0; x < Side; ++x)
                {
                    Position p;
                    p.cx = entry.first.first;
                    p.cy = entry.first.second;
                    p.x = x + .5;
                    p.y = y + .5;
                    Point q = Project(p, r);
                    if (q.x < -100 || q.x > r.Width() + 100 || q.y < -60 || q.y > r.Height() + 120)
                        continue;
                    const auto h = Hash(p.cx * Side + x, p.cy * Side + y);
                    float shade = float(h % 9) * .004f;
                    bool road = x == 7 || x == 8 || y == 7 || y == 8;
                    Color c = road ? Color(.28f + shade, .265f + shade, .22f + shade)
                                   : Color(.18f + shade, .235f + shade, .20f + shade);
                    int tile = entry.second.tiles[y * Side + x];
                    if (tile == 2)
                        c = Color(.12f, .205f + shade, .225f + shade);
                    r.Polygon({{q.x - 32, q.y}, {q.x, q.y - 16}, {q.x + 32, q.y}, {q.x, q.y + 16}},
                              c);
                    if (tile == 1)
                        enqueue(p,
                                [&, q, h]
                                {
                                    Tree(r, q, int(h % 3));
                                });
                    if (tile == 0 && h % 7 == 0 && !road)
                        r.Rect(q.x, q.y, 3, 2, Color(.36f, .39f, .29f));
                }
            Position altar = Landmark(entry.first);
            Point q = Project(altar, r);
            bool taken = collected_.count(entry.first) != 0;
            int kind = int(Hash(entry.first.first, entry.first.second) % 3);
            enqueue(
                altar,
                [&, q, taken, kind]
                {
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
                    r.Polygon(
                        {{q.x - 17, q.y - 5}, {q.x, q.y - 14}, {q.x + 17, q.y - 5}, {q.x, q.y + 4}},
                        Color(.45f, .45f, .37f));
                    r.Rect(q.x - 8, q.y - 24, 16, 18, Color(.33f, .36f, .33f));
                    if (!taken)
                    {
                        // Only the HDR flame is geometry; its glow comes from post-process bloom.
                        r.Ellipse(q.x,
                                  q.y - 25,
                                  5,
                                  8 + float(std::sin(time_ * 3)) * 2,
                                  Color(3.2f, 1.9f, .65f));
                    }
                });
            if (entry.first == Key{0, 0})
            {
                Position house = altar;
                house.x = 5;
                house.y = 5;
                Point h = Project(house, r);
                enqueue(house,
                        [&, h]
                        {
                            House(r, h);
                        });
                house.x = 11;
                house.y = 4;
                h = Project(house, r);
                enqueue(house,
                        [&, h]
                        {
                            House(r, h);
                        });
            }
        }
        for (const auto& n : npcs_)
        {
            if (std::abs(n.pos.cx - player_.cx) > 2 || std::abs(n.pos.cy - player_.cy) > 2)
                continue;
            Point q = Project(n.pos, r);
            auto id = n.id;
            enqueue(n.pos,
                    [&, q, id]
                    {
                        Person(r, q, Color(.32f, .43f, .47f), false);
                        r.Text(q.x - 22, q.y - 53, "ECHO " + Number(id), Gold);
                    });
        }
        for (const auto& enemy : farming_.enemies)
        {
            if (enemy.hp <= 0 || std::abs(enemy.pos.cx - player_.cx) > 2 ||
                std::abs(enemy.pos.cy - player_.cy) > 2)
                continue;
            if (enemy.boss && enemy.pending)
            {
                // World-space telegraph: its target is locked when the boss begins winding up.
                for (int i = 0; i < 48; ++i)
                {
                    double a = i * 6.2831853 / 48, b = (i + 1) * 6.2831853 / 48;
                    auto point = [&](double angle, double radius)
                    {
                        Position p = enemy.aim;
                        p.x += std::cos(angle) * radius;
                        p.y += std::sin(angle) * radius;
                        return Project(p, r);
                    };
                    r.Polygon({point(a, 2.5), point(a, 2.6), point(b, 2.6), point(b, 2.5)},
                              Color(1, .25f, .2f, .7f));
                }
            }
            enqueue(enemy.pos,
                    [&, enemy]
                    {
                        DrawFarmingEnemy(r, enemy);
                    });
        }
        for (const auto& item : farming_.loot)
        {
            if (std::abs(item.pos.cx - player_.cx) > 2 || std::abs(item.pos.cy - player_.cy) > 2)
                continue;
            Point q = Project(item.pos, r);
            enqueue(item.pos,
                    [&, q, item]
                    {
                        Color c = item.kind == LootKind::Soul
                                      ? Color(.3f, .7f, 1.5f)
                                      : (item.kind == LootKind::Shard ? Color(.85f, .7f, .4f)
                                                                      : Color(.4f, 1.1f, .5f));
                        float y = q.y - 5 + float(std::sin(time_ * 4)) * 2;
                        r.Polygon({{q.x, y - 5}, {q.x + 4, y}, {q.x, y + 5}, {q.x - 4, y}}, c);
                    });
        }
        for (const auto& shot : projectiles_)
        {
            Point q = Project(shot.pos, r, 22);
            enqueue(shot.pos,
                    [&, q]
                    {
                        r.Ellipse(q.x, q.y, 4, 3, Color(2.5f, 1.5f, .6f));
                    });
        }
        Point player = Project(player_, r);
        enqueue(player_,
                [&, player]
                {
                    Person(r, player, Color(.63f, .40f, .23f), true);
                });
        std::stable_sort(objects.begin(),
                         objects.end(),
                         [](const Object& a, const Object& b)
                         {
                             return a.depth < b.depth;
                         });
        for (auto& o : objects)
            o.draw();
        r.EndScene(); // World-only HDR and lens effects; HUD stays sharp.
        // Letterbox-like panels retain a quiet, readable field of play.
        r.Rect(0, 0, float(r.Width()), 90, Color(.045f, .065f, .073f, .95f));
        r.Text(28, 33, "ASH / AFTERLIGHT", Gold, true);
        r.Text(28, 56, "ONE LIFE ENDS. ANOTHER BEGINS.", Muted);
        r.Rect(28, 68, 160, 5, Color(.22f, .24f, .23f));
        r.Rect(28, 68, 160.f * hp_ / MaxHealth(), 5, Color(.68f, .39f, .30f));
        r.Text(214,
               73,
               "VITALITY " + std::to_string(hp_) + "/" + std::to_string(MaxHealth()) +
                   "   EMBERS " + std::to_string(relics_),
               Ink);
        r.Text(float(r.Width() - 325),
               32,
               "LIFE " + Number(nextId_) + "  /  ECHOES " + Number(npcs_.size()),
               Gold);
        r.Text(float(r.Width() - 325),
               54,
               "REGION " + std::to_string(player_.cx) + ", " + std::to_string(player_.cy),
               Muted);
        std::ostringstream effectStatus;
        effectStatus << (r.HasHDR() ? (r.Effects().enabled ? "HDR ON" : "HDR OFF")
                                    : "HDR UNAVAILABLE")
                     << "  EXP " << std::fixed << std::setprecision(2) << r.Effects().exposure
                     << "  F1-F5 / [ ]";
        r.Text(float(r.Width() - 325), 76, effectStatus.str(), Muted);
        float bottom = float(r.Height() - 96);
        r.Rect(0, bottom, float(r.Width()), 96, Color(.045f, .065f, .073f, .96f));
        r.Text(28, bottom + 25, message_, Gold);
        r.Text(28,
               bottom + 49,
               "WASD Move   T Auto-fire   SPACE Fire   E Interact   U Upgrade   J Journal   P Save",
               Ink);
        r.Text(28, bottom + 73, "", Muted);
        // Discovery overview: each cell represents one loaded chunk, not a finite world boundary.
        float mx = float(r.Width() - 130), my = 110;
        r.Rect(mx - 12, my - 10, 120, 132, Color(.04f, .06f, .07f, .88f));
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x)
            {
                Color c = visited_.count({player_.cx + x, player_.cy + y})
                              ? Color(.38f, .43f, .37f)
                              : Color(.16f, .22f, .21f);
                if (x == 0 && y == 0)
                    c = Gold;
                r.Rect(mx + (x + 2) * 18, my + (y + 2) * 18, 15, 15, c);
            }
        r.Text(mx, my + 108, "LOCAL REGION", Muted);
        DrawFarmingHUD(r);
        if (journal_)
        {
            r.Rect(26, 110, 430, 230, Color(.04f, .06f, .07f, .96f));
            r.Text(46, 143, "THE LIFE YOU ARE WRITING", Gold, true);
            r.Text(46, 177, "Kindness: " + std::to_string(traits_.kindness), Ink);
            r.Text(46, 201, "Defiance: " + std::to_string(traits_.courage), Ink);
            r.Text(46, 225, "Curiosity: " + std::to_string(traits_.curiosity), Ink);
            r.Text(46,
                   255,
                   "Regions found: " + Number(visited_.size()) +
                       "   Shades defeated: " + std::to_string(kills_),
                   Muted);
            r.Text(46, 283, "At death, these tendencies become one new echo.", Gold);
            r.Text(46, 311, "J / ESC: close", Muted);
        }
        if (dialogOpen_ && talking_ >= 0)
        {
            float top = float(r.Height() - 282), width = float(r.Width() - 64);
            r.Rect(32, top, width, 176, Color(.055f, .075f, .083f, .98f));
            const auto& n = npcs_[talking_];
            r.Text(52, top + 29, "ECHO " + Number(n.id) + " / " + Nature(n.traits), Gold, true);
            // Word-wrap to the available panel width using the bitmap font's conservative advance.
            std::istringstream words(speech_);
            std::string word, line;
            float yy = top + 57;
            size_t columns = static_cast<size_t>(std::max(20.f, (width - 40) / 7.f));
            while (words >> word)
            {
                if (line.size() + word.size() + 1 > columns)
                {
                    r.Text(52, yy, line, Ink);
                    yy += 19;
                    line.clear();
                }
                if (!line.empty())
                    line += ' ';
                line += word;
            }
            if (!line.empty())
                r.Text(52, yy, line, Ink);
            r.Text(52,
                   top + 133,
                   "1: Ask about memory   2: Ask for a rumor   3: Share an ember   E / ESC: leave",
                   Gold);
            r.Text(
                52,
                top + 156,
                "Local dialogue prototype | Memories and trust persist | AI service not connected",
                Muted);
        }
        if (newGamePrompt_)
        {
            r.Rect(0, 0, float(r.Width()), float(r.Height()), Color(0, 0, 0, .65f));
            float x = float(r.Width() / 2 - 260), y = float(r.Height() / 2 - 65);
            r.Rect(x, y, 520, 130, Color(.06f, .08f, .09f));
            r.Text(x + 24, y + 34, "START A NEW WORLD?", Gold, true);
            r.Text(x + 24,
                   y + 65,
                   "Level, items and NPCs reset. Current save will be backed up.",
                   Ink);
            r.Text(x + 24, y + 98, "Y: New game    N / ESC: Continue current world", Gold);
        }
    }
} // namespace ash
