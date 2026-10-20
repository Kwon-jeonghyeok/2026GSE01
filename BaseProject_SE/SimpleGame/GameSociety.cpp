#include "stdafx.h"
#include "Game.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <cstring>

namespace ash
{
    const char* RoleName(SocialRole role)
    {
        const char* names[] = {
            "주민", "생산자", "상인", "수호자", "약탈자", "무법자", "기회주의자"};
        return names[static_cast<int>(role)];
    }

    const char* ActionName(SocialAction action)
    {
        const char* names[] = {"휴식",
                               "이동",
                               "생산",
                               "거래",
                               "도주",
                               "전투",
                               "식사",
                               "사망",
                               "탐험",
                               "귀향",
                               "건설",
                               "수련",
                               "편지 배달",
                               "이주"};
        return names[static_cast<int>(action)];
    }

    SocialRole InheritedRole(const LifeRecord& life)
    {
        if (!life.good && !life.harm)
            return SocialRole::Resident;
        if (life.good > life.harm * 1.5)
            return life.trades > life.kills ? SocialRole::Merchant : SocialRole::Guard;
        if (life.harm > life.good * 1.5)
            return life.loots > life.attacks ? SocialRole::Raider : SocialRole::Outlaw;
        return SocialRole::Opportunist;
    }

    NPCActor* Game::Citizen(std::uint64_t id)
    {
        for (const auto& n : npcs_)
            if (n->id == id)
                return n.get();
        return nullptr;
    }

    void Game::WriteSocialLog(const std::string& text)
    {
        if (!socialLog_)
        {
            if (savePath_.empty())
                return;
            const auto directory =
                savePath_.substr(0, savePath_.find_last_of(L"\\/")) + L"\\SocietyLogs";
            CreateDirectoryW(directory.c_str(), nullptr);
            socialLogBase_ =
                directory + L"\\session-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count());
            socialLog_ = std::make_shared<std::ofstream>((socialLogBase_ + L"-0.log").c_str());
            if (!*socialLog_)
                std::cerr << "[Society] Cannot open log file.\n";
            else
                *socialLog_ << "schema=1 player_id=0 world_seed=" << farming_.seed << '\n';
        }
        if (!*socialLog_)
            return;
        if (socialLog_->tellp() >= std::streampos(2 * 1024 * 1024))
        {
            socialLog_->close();
            socialLogPart_ = (socialLogPart_ + 1) % 4;
            socialLog_->open(
                (socialLogBase_ + L"-" + std::to_wstring(socialLogPart_) + L".log").c_str(),
                std::ios::trunc);
            *socialLog_ << "schema=1 rotated=true\n";
        }
        *socialLog_ << text << '\n';
    }

    void Game::SocialEventLog(const std::string& text,
                              std::uint64_t actor,
                              std::uint64_t target,
                              const Position& pos)
    {
        SocialEvent event;
        event.id = society_.nextEvent++;
        event.life = society_.life.id;
        event.actor = actor;
        event.target = target;
        event.time = society_.time;
        event.region = {pos.cx, pos.cy};
        event.text = text;
        society_.events.push_back(event);
        if (society_.events.size() > SocietyConfig::JournalLimit)
            society_.events.pop_front();
        std::ostringstream line;
        line << std::setprecision(12) << "event=" << event.id << " life=" << event.life
             << " time=" << event.time << " actor=" << actor << " target=" << target
             << " region=" << pos.cx << ',' << pos.cy << " " << text;
        WriteSocialLog(line.str());
    }

    void Game::InitializeSociety()
    {
        for (auto& enemy : farming_.enemies)
        {
            if (!enemy->worldId)
                enemy->worldId = (std::uint64_t(1) << 63) | society_.nextMonster++;
            enemy->defeatRecorded = enemy->hp <= 0;
        }
        if (loadFailed_)
            return;
        if (!society_.initialized)
        {
            society_.initialized = true;
            society_.random = farming_.seed ? farming_.seed : 2026;
        }
        InitializeSettlements();
    }

    void Game::EvaluateLife(const char* event, std::uint64_t target, const Position& pos)
    {
        auto& life = society_.life;
        const int oldGood = life.good, oldHarm = life.harm;
        auto add = [](int& value, int amount)
        {
            value = std::min(1000000, value + amount);
        };
        if (std::strcmp(event, "kill") == 0)
        {
            add(life.good, SocietyConfig::KillGood);
            add(life.kills, 1);
        }
        else if (std::strcmp(event, "trade") == 0)
        {
            add(life.good, SocietyConfig::TradeGood);
            add(life.trades, 1);
        }
        else if (std::strcmp(event, "attack") == 0)
        {
            add(life.harm, SocietyConfig::AttackHarm);
            add(life.attacks, 1);
        }
        else if (std::strcmp(event, "loot") == 0)
        {
            add(life.harm, SocietyConfig::LootHarm);
            add(life.loots, 1);
        }
        SocialEventLog(std::string("evaluation kind=") + event +
                           " good=" + std::to_string(oldGood) + "->" + std::to_string(life.good) +
                           " harm=" + std::to_string(oldHarm) + "->" + std::to_string(life.harm),
                       0,
                       target,
                       pos);
    }

    void Game::CreateSuccessor()
    {
        if (society_.life.successor)
            return;
        auto n = std::make_shared<NPCActor>();
        n->id = nextId_++;
        n->traits = traits_;
        n->social.birthLife = society_.life.id;
        n->social.role = InheritedRole(society_.life);
        n->pos = player_;
        bool placed = false;
        for (int radius = 0; radius <= 4 && !placed; ++radius)
            for (int y = -radius; y <= radius && !placed; ++y)
                for (int x = -radius; x <= radius && !placed; ++x)
                {
                    Position candidate = player_;
                    candidate.x = std::floor(candidate.x) + x + .5;
                    candidate.y = std::floor(candidate.y) + y + .5;
                    Normalize(candidate);
                    if (chunks_.count({candidate.cx, candidate.cy}) && Tile(candidate) == 0)
                    {
                        n->pos = candidate;
                        placed = true;
                    }
                }
        if (!placed)
        {
            n->pos = Position{};
            n->pos.x = 8.5;
            n->pos.y = 8.5;
        }
        Key hometown = NearestVillage(n->pos);
        int house = FreeHouse(hometown);
        if (house < 0)
            for (const auto& candidate : VillageCenters())
                if ((house = FreeHouse(candidate)) >= 0)
                {
                    hometown = candidate;
                    break;
                }
        n->social.house = house;
        n->social.home = house >= 0 ? HousePosition(hometown, house, true) : VillageHome(n->pos);
        n->social.preference = int((Hash(Coord(n->id), 71) ^ farming_.seed) % 7);
        n->social.knowledge[hometown] = ObserveVillage(hometown);
        // Player ID 0 belongs to the current life only. Its relationships now point to the echo.
        for (const auto& person : npcs_)
        {
            auto& social = person->social;
            const auto previous = social.relations.find(0);
            if (previous != social.relations.end())
            {
                social.relations[n->id] = previous->second;
                social.relations.erase(previous);
            }
            if (social.target == 0)
            {
                social.hasGoal = social.hasWaypoint = false;
                social.decision = 0;
                if (social.health > 0)
                    SetSocialAction(*person, SocialAction::Rest);
            }
            person->trust = 0;
            person->conversations = 0;
        }
        SocialEventLog(
            "life_relations_transferred successor=" + std::to_string(n->id), n->id, 0, n->pos);
        society_.life.successor = n->id;
        npcs_.push_back(n);
        RefreshVillage(hometown);
        SocialEventLog(
            std::string("successor_created role=") + RoleName(n->social.role), n->id, 0, n->pos);
        society_.history.push_back(society_.life);
        const auto next = society_.life.id + 1;
        society_.life = LifeRecord{};
        society_.life.id = next;
        for (const auto& person : npcs_)
        {
            person->social.lastTradeScore = society_.time - SocietyConfig::TradeScoreSeconds;
            person->social.lastAttackScore = society_.time - SocietyConfig::AttackScoreSeconds;
        }
    }

    void Game::SetSocialAction(NPCActor& n, SocialAction action)
    {
        if (n.social.action == action)
            return;
        SocialEventLog(std::string("state=") + ActionName(n.social.action) + "->" +
                           ActionName(action),
                       n.id,
                       n.social.target,
                       n.pos);
        n.social.action = action;
    }

    void Game::UpdateSociety(double dt)
    {
        const auto begin = std::chrono::steady_clock::now();
        society_.time += dt;
        UpdateSettlementNetwork(dt);
        scene_.Update(*this, ActorPhase::Passive, dt);
        socialCpuMs_ +=
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin)
                .count();
        if (society_.time - socialReportTime_ >= 1)
        {
            size_t active = 0, dormant = 0, dead = 0, exploring = 0, building = 0;
            int highestLevel = 1;
            for (const auto& n : npcs_)
            {
                highestLevel = std::max(highestLevel, n->social.level);
                if (n->social.health > 0 && chunks_.count({n->pos.cx, n->pos.cy}))
                {
                    exploring += n->social.ambition == CitizenGoal::Explore;
                    building += n->social.ambition == CitizenGoal::Build;
                }
                if (n->social.health <= 0)
                    ++dead;
                else if (chunks_.count({n->pos.cx, n->pos.cy}) || n->social.journey)
                    ++active;
                else
                    ++dormant;
            }
            std::ostringstream line;
            line << "[Society] time=" << society_.time << " active=" << active
                 << " dormant=" << dormant << " dead=" << dead << " decisions=" << socialDecisions_
                 << " paths=" << socialPaths_ << " cpu_ms/window=" << socialCpuMs_
                 << " exploring=" << exploring << " building=" << building
                 << " npc_max_level=" << highestLevel;
            WriteSocialLog(line.str());
            std::cout << line.str() << '\n';
            if (socialLog_)
                socialLog_->flush();
            socialReportTime_ = society_.time;
            socialDecisions_ = socialPaths_ = 0;
            socialCpuMs_ = 0;
        }
    }
} // namespace ash
