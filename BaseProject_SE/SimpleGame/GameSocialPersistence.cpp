#include "stdafx.h"
#include "Game.h"
#include <cmath>
#include <iomanip>
#include <set>

namespace ash
{
    namespace
    {
        void WriteLife(std::ostream& s, const LifeRecord& l)
        {
            s << l.id << ' ' << l.successor << ' ' << l.good << ' ' << l.harm << ' ' << l.kills
              << ' ' << l.trades << ' ' << l.attacks << ' ' << l.loots << '\n';
        }

        bool ReadLife(std::istream& s, LifeRecord& l)
        {
            if (!(s >> l.id >> l.successor >> l.good >> l.harm >> l.kills >> l.trades >>
                  l.attacks >> l.loots) ||
                !l.id || l.id > 1000000)
                return false;
            for (int value : {l.good, l.harm, l.kills, l.trades, l.attacks, l.loots})
                if (value < 0 || value > 1000000)
                    return false;
            return true;
        }

        bool Stock(std::istream& s, Inventory& i)
        {
            return bool(s >> i.food >> i.coins) && i.food >= 0 && i.coins >= 0 &&
                   i.food <= SocietyConfig::MaxStock && i.coins <= SocietyConfig::MaxStock;
        }

        bool Finite(double value, double low, double high)
        {
            return std::isfinite(value) && value >= low && value <= high;
        }

        bool ReadLocation(std::istream& s, Position& p)
        {
            return bool(s >> p.cx >> p.cy >> p.x >> p.y) && p.cx >= -1000000000000LL &&
                   p.cx <= 1000000000000LL && p.cy >= -1000000000000LL && p.cy <= 1000000000000LL &&
                   Finite(p.x, 0, 15.999999999999) && Finite(p.y, 0, 15.999999999999);
        }
    } // namespace

    void Game::SaveSociety(std::ostream& s) const
    {
        s << "SOCIETY 4\n"
          << society_.initialized << ' ' << society_.time << ' ' << society_.random << ' '
          << society_.nextEvent << ' ' << society_.nextMonster << '\n';
        WriteLife(s, society_.life);
        s << society_.player.food << ' ' << society_.player.coins << '\n';
        s << society_.history.size() << '\n';
        for (const auto& life : society_.history)
            WriteLife(s, life);
        s << npcs_.size() << '\n';
        for (const auto& n : npcs_)
        {
            const auto& a = n->social;
            s << n->id << ' ' << int(a.role) << ' ' << int(a.action) << ' ' << a.native << ' '
              << a.birthLife << ' ' << a.health << ' ' << a.hunger << ' ' << a.hungerClock << ' '
              << a.work << ' ' << a.cooldown << ' ' << a.inventory.food << ' ' << a.inventory.coins
              << ' ' << a.home.cx << ' ' << a.home.cy << ' ' << a.home.x << ' ' << a.home.y << ' '
              << a.lastTradeScore << ' ' << a.lastAttackScore << ' ' << a.target << ' ' << a.hasGoal
              << ' ' << a.goal.cx << ' ' << a.goal.cy << ' ' << a.goal.x << ' ' << a.goal.y << '\n';
            s << a.relations.size() << '\n';
            for (const auto& r : a.relations)
                s << r.first << ' ' << r.second << '\n';
        }
        s << farming_.enemies.size() << '\n';
        for (const auto& enemy : farming_.enemies)
            s << enemy->worldId << '\n';
        s << society_.events.size() << '\n';
        for (const auto& e : society_.events)
            s << e.id << ' ' << e.life << ' ' << e.actor << ' ' << e.target << ' ' << e.time << ' '
              << e.region.first << ' ' << e.region.second << ' ' << std::quoted(e.text) << '\n';
        s << society_.villages.size() << '\n';
        for (const auto& key : society_.villages)
            s << key.first << ' ' << key.second << '\n';
        s << npcs_.size() << '\n';
        for (const auto& n : npcs_)
        {
            const auto& a = n->social;
            s << n->id << ' ' << a.level << ' ' << a.experience << ' ' << a.materials << ' '
              << a.expeditions << ' ' << a.fatigue << ' ' << a.goalTime << ' ' << a.planDelay << ' '
              << a.lastExperienceTrade << ' ' << int(a.ambition) << ' ' << a.choices << ' '
              << a.destination.cx << ' ' << a.destination.cy << ' ' << a.destination.x << ' '
              << a.destination.y << '\n';
        }
        s << society_.development.size() << '\n';
        for (const auto& entry : society_.development)
            s << entry.first.first << ' ' << entry.first.second << ' ' << entry.second.level << ' '
              << entry.second.materials << ' ' << entry.second.construction << '\n';
        SaveSettlements(s);
    }

    bool Game::LoadSociety(std::istream& s,
                           SocietyState& state,
                           std::vector<std::shared_ptr<NPCActor>>& people)
    {
        std::string magic;
        int version = 0;
        if (!(s >> magic >> version) || magic != "SOCIETY" || (version < 1 || version > 4) ||
            !(s >> state.initialized >> state.time >> state.random >> state.nextEvent >>
              state.nextMonster) ||
            !state.initialized || !Finite(state.time, 0, 1e12) || !state.random ||
            !state.nextEvent || !state.nextMonster || state.nextMonster > 10000000 ||
            !ReadLife(s, state.life) || state.life.successor || !Stock(s, state.player))
            return false;
        size_t count = 0;
        if (!(s >> count) || count >= 1000000 || count != state.life.id - 1)
            return false;
        std::set<std::uint64_t> successors;
        for (size_t i = 0; i < count; ++i)
        {
            LifeRecord l;
            if (!ReadLife(s, l) || l.id != i + 1 || !l.successor || l.successor > people.size() ||
                !successors.insert(l.successor).second)
                return false;
            state.history.push_back(l);
        }
        if (!(s >> count) || count != people.size())
            return false;
        for (auto& n : people)
        {
            auto& a = n->social;
            std::uint64_t id = 0;
            int role = 0, action = 0;
            if (!(s >> id >> role >> action >> a.native >> a.birthLife >> a.health >> a.hunger >>
                  a.hungerClock >> a.work >> a.cooldown) ||
                id != n->id || role < 0 || role > 6 || action < 0 ||
                action > (version >= 4   ? 13
                          : version >= 3 ? 11
                                         : 7) ||
                a.health < 0 || a.health > (version >= 3 ? 155 : SocietyConfig::NPCHealth) ||
                !Finite(a.hunger, 0, 100) ||
                !Finite(a.hungerClock, 0, SocietyConfig::HungerSeconds) ||
                !Finite(a.work, 0, SocietyConfig::WorkSeconds) ||
                !Finite(a.cooldown, 0, SocietyConfig::ActionSeconds) || !Stock(s, a.inventory) ||
                !ReadLocation(s, a.home) || !(s >> a.lastTradeScore >> a.lastAttackScore) ||
                !Finite(a.lastTradeScore, -SocietyConfig::TradeScoreSeconds, state.time) ||
                !Finite(a.lastAttackScore, -SocietyConfig::AttackScoreSeconds, state.time))
                return false;
            if (!(s >> a.target >> a.hasGoal) || a.target > people.size() ||
                !ReadLocation(s, a.goal))
                return false;
            if (a.native ? a.birthLife != 0
                         : (!a.birthLife || a.birthLife >= state.life.id ||
                            state.history[a.birthLife - 1].successor != n->id))
                return false;
            a.role = static_cast<SocialRole>(role);
            a.action = a.health ? static_cast<SocialAction>(action) : SocialAction::Dead;
            size_t relations = 0;
            if (!(s >> relations) || relations > people.size() + 1)
                return false;
            for (size_t i = 0; i < relations; ++i)
            {
                std::uint64_t other = 0;
                int value = 0;
                if (!(s >> other >> value) || other > people.size() || value < -100 ||
                    value > 100 || !a.relations.emplace(other, value).second)
                    return false;
            }
        }
        if (!(s >> count) || count != farming_.enemies.size())
            return false;
        std::set<std::uint64_t> monsters;
        for (auto& enemy : farming_.enemies)
        {
            if (!(s >> enemy->worldId) || !(enemy->worldId & (std::uint64_t(1) << 63)) ||
                (enemy->worldId & ~(std::uint64_t(1) << 63)) == 0 ||
                (enemy->worldId & ~(std::uint64_t(1) << 63)) >= state.nextMonster ||
                !monsters.insert(enemy->worldId).second)
                return false;
            enemy->defeatRecorded = enemy->hp <= 0;
        }
        if (!(s >> count) || count > SocietyConfig::JournalLimit)
            return false;
        std::uint64_t previous = 0;
        for (size_t i = 0; i < count; ++i)
        {
            SocialEvent e;
            if (!(s >> e.id >> e.life >> e.actor >> e.target >> e.time >> e.region.first >>
                  e.region.second >> std::quoted(e.text)) ||
                e.id <= previous || e.id >= state.nextEvent || !e.life || e.life > state.life.id ||
                !Finite(e.time, 0, state.time) || e.text.size() > 1024 ||
                e.region.first < -1000000000000LL || e.region.first > 1000000000000LL ||
                e.region.second < -1000000000000LL || e.region.second > 1000000000000LL)
                return false;
            previous = e.id;
            state.events.push_back(std::move(e));
        }
        if (version == 1)
        {
            state.villages.insert({0, 0});
            migrateSave_ = true;
        }
        else
        {
            if (!(s >> count) || count > 166666)
                return false;
            for (size_t i = 0; i < count; ++i)
            {
                Key key;
                if (!(s >> key.first >> key.second) || key.first < -1000000000000LL ||
                    key.first > 1000000000000LL || key.second < -1000000000000LL ||
                    key.second > 1000000000000LL || (version >= 4 && VillageKey(key) != key) ||
                    !state.villages.insert(key).second)
                    return false;
            }
            if (!state.villages.count({0, 0}))
                return false;
        }
        if (version < 3)
        {
            migrateSave_ = true;
            for (auto& n : people)
                n->social.planDelay = 2 + double(n->id % 17);
        }
        else
        {
            if (!(s >> count) || count != people.size())
                return false;
            for (auto& n : people)
            {
                auto& a = n->social;
                std::uint64_t id = 0;
                int goal = 0;
                if (!(s >> id >> a.level >> a.experience >> a.materials >> a.expeditions >>
                      a.fatigue >> a.goalTime >> a.planDelay >> a.lastExperienceTrade >> goal >>
                      a.choices) ||
                    id != n->id || a.level < 1 || a.level > 20 || a.experience < 0 ||
                    a.experience >= 20 + a.level * 10 || (a.level == 20 && a.experience != 0) ||
                    a.health > CitizenMaxHealth(a) || a.materials < 0 ||
                    a.materials > SocietyConfig::MaxStock || a.expeditions < 0 ||
                    a.expeditions > 1000000 || !Finite(a.fatigue, 0, 100) ||
                    !Finite(a.goalTime, 0, 121) || !Finite(a.planDelay, 0, 60) ||
                    !Finite(a.lastExperienceTrade, -30, state.time) || goal < 0 || goal > 5 ||
                    a.choices > 1000000000000ULL || !ReadLocation(s, a.destination))
                    return false;
                a.ambition = static_cast<CitizenGoal>(goal);
            }
            if (!(s >> count) || count > state.villages.size())
                return false;
            for (size_t i = 0; i < count; ++i)
            {
                Key key;
                VillageProgress village;
                if (!(s >> key.first >> key.second >> village.level >> village.materials >>
                      village.construction) ||
                    !state.villages.count(key) || village.level < 1 || village.level > 5 ||
                    village.materials < 0 || village.materials > SocietyConfig::MaxStock ||
                    village.construction < 0 || village.construction >= village.level * 12 ||
                    !state.development.emplace(key, village).second)
                    return false;
            }
        }
        if (version >= 4)
        {
            if (!LoadSettlements(s, state, people))
                return false;
        }
        else
            migrateSave_ = true;
        return true;
    }
} // namespace ash
