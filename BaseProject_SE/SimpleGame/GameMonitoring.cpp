#include "stdafx.h"
#include "Game.h"
#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace ash
{
    namespace
    {
        void String(std::ostream& out, const std::string& value)
        {
            static const char hex[] = "0123456789abcdef";
            out << '"';
            for (unsigned char c : value)
            {
                if (c == '"' || c == '\\')
                    out << '\\' << char(c);
                else if (c < 0x20)
                    out << "\\u00" << hex[c >> 4] << hex[c & 15];
                else
                    out << char(c);
            }
            out << '"';
        }

        double Number(double value)
        {
            return std::isfinite(value) ? value : 0;
        }

        void Location(std::ostream& out, const Position& p)
        {
            out << "{\"cx\":" << p.cx << ",\"cy\":" << p.cy << ",\"x\":" << Number(p.x)
                << ",\"y\":" << Number(p.y) << '}';
        }

        std::string KeyText(Key key)
        {
            return std::to_string(key.first) + "," + std::to_string(key.second);
        }

        struct VillageSummary
        {
            size_t alive = 0, dead = 0, active = 0, present = 0, monsters = 0;
            std::int64_t food = 0, coins = 0, carriedMaterials = 0;
            double health = 0, hunger = 0, fatigue = 0, level = 0;
            std::array<size_t, 7> roles{};
            std::array<size_t, 14> actions{};
            size_t homes = 0, couriers = 0, migrants = 0;
        };
    } // namespace

    std::string Game::MonitoringJSON(std::uint64_t sequence,
                                     double fps,
                                     double frameMs,
                                     std::uint64_t drawCalls) const
    {
        // Game thread only. The server receives the completed immutable JSON string.
        const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        std::map<Key, VillageSummary> villages;
        for (const auto& key : society_.villages)
            villages.emplace(key, VillageSummary{});
        size_t alive = 0, dead = 0, active = 0, native = 0, echoes = 0, unassigned = 0;
        for (const auto& n : npcs_)
        {
            const auto& a = n->social;
            const bool loaded = chunks_.count({n->pos.cx, n->pos.cy}) != 0;
            const auto home = villages.find(VillageKey({a.home.cx, a.home.cy}));
            if (a.health <= 0)
            {
                ++dead;
                if (home != villages.end())
                    ++home->second.dead;
                continue;
            }
            ++alive;
            active += loaded || a.journey != 0;
            native += a.native;
            echoes += !a.native;
            const auto current = villages.find(VillageKey({n->pos.cx, n->pos.cy}));
            if (current != villages.end())
                ++current->second.present;
            if (home == villages.end())
            {
                ++unassigned;
                continue;
            }
            auto& summary = home->second;
            ++summary.alive;
            summary.homes += a.house >= 0;
            summary.couriers += (a.journey == 1 || a.journey == 2);
            summary.migrants += a.journey == 3;
            summary.active += loaded || a.journey != 0;
            summary.food += a.inventory.food;
            summary.coins += a.inventory.coins;
            summary.carriedMaterials += a.materials;
            summary.health += a.health;
            summary.hunger += a.hunger;
            summary.fatigue += a.fatigue;
            summary.level += a.level;
            ++summary.roles[static_cast<size_t>(a.role)];
            ++summary.actions[static_cast<size_t>(a.action)];
        }
        size_t mobAlive = 0, mobLoaded = 0, bossAlive = 0;
        for (const auto& e : farming_.enemies)
            if (e->hp > 0)
            {
                ++mobAlive;
                mobLoaded += chunks_.count({e->pos.cx, e->pos.cy}) != 0;
                bossAlive += e->boss;
                const auto village = villages.find(VillageKey({e->pos.cx, e->pos.cy}));
                if (village != villages.end())
                    ++village->second.monsters;
            }
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::fixed << std::setprecision(3) << std::boolalpha;
        out << "{\"schema_version\":1,\"type\":\"world_snapshot\",\"sequence\":\"" << sequence
            << "\",\"timestamp_ms\":" << timestamp << ",\"world_seed\":\"" << farming_.seed
            << "\",\"simulation_seconds\":" << Number(society_.time)
            << ",\"paused\":" << (settingsOpen_ || mapOpen_ || journal_ || dialogOpen_ || newGamePrompt_)
            << ",\"pause_reason\":";
        String(out,
               settingsOpen_ ? "설정"
               : newGamePrompt_ ? "새 세계 확인"
               : mapOpen_     ? "지도"
               : journal_     ? "기록"
               : dialogOpen_  ? "대화"
                              : "");
        out << ",\"loaded_chunks\":" << chunks_.size()
            << ",\"player\":{\"level\":" << farming_.level << ",\"health\":" << hp_
            << ",\"life\":\"" << society_.life.id << "\",\"position\":";
        Location(out, player_);
        out << "},\"performance\":{\"fps\":" << Number(fps) << ",\"frame_ms\":" << Number(frameMs)
            << ",\"draw_calls_last\":" << drawCalls
            << "},\"counts\":{\"npc_total\":" << npcs_.size() << ",\"npc_alive\":" << alive
            << ",\"npc_dead\":" << dead << ",\"npc_active\":" << active
            << ",\"npc_dormant\":" << alive - active << ",\"native_alive\":" << native
            << ",\"echo_alive\":" << echoes << ",\"npc_unassigned\":" << unassigned
            << ",\"mob_alive\":" << mobAlive << ",\"mob_loaded\":" << mobLoaded
            << ",\"mob_tracked\":" << farming_.enemies.size() << ",\"boss_alive\":" << bossAlive
            << ",\"letters_in_transit\":" << society_.letters.size()
            << ",\"villages\":" << villages.size() << "},\"villages\":[";
        bool comma = false;
        for (const auto& entry : villages)
        {
            if (comma)
                out << ',';
            comma = true;
            const auto& key = entry.first;
            const auto& v = entry.second;
            const auto found = society_.development.find(key);
            const VillageProgress progress =
                found == society_.development.end() ? VillageProgress{} : found->second;
            out << "{\"id\":";
            String(out, KeyText(key));
            out << ",\"name\":";
            String(out, VillageName(key));
            out << ",\"cx\":" << key.first << ",\"cy\":" << key.second << ",\"loaded\":"
                << (std::any_of(chunks_.begin(),
                                chunks_.end(),
                                [&](const auto& chunk)
                                {
                                    return VillageKey(chunk.first) == key;
                                }))
                << ",\"level\":" << progress.level << ",\"materials\":" << progress.materials
                << ",\"construction\":" << progress.construction
                << ",\"construction_required\":" << (progress.level < 5 ? progress.level * 12 : 0)
                << ",\"houses\":" << v.homes
                << ",\"area_chunks\":9,\"capacity\":" << SocietyConfig::HouseCapacity
                << ",\"couriers\":" << v.couriers << ",\"migrants\":" << v.migrants
                << ",\"tendency\":";
            String(out, TendencyName(progress.tendency));
            out << ",\"alive\":" << v.alive << ",\"dead\":" << v.dead << ",\"active\":" << v.active
                << ",\"dormant\":" << v.alive - v.active << ",\"present\":" << v.present
                << ",\"monsters\":" << v.monsters << ",\"resident_food\":" << v.food
                << ",\"resident_coins\":" << v.coins
                << ",\"carried_materials\":" << v.carriedMaterials
                << ",\"avg_health\":" << (v.alive ? v.health / v.alive : 0)
                << ",\"avg_hunger\":" << (v.alive ? v.hunger / v.alive : 0)
                << ",\"avg_fatigue\":" << (v.alive ? v.fatigue / v.alive : 0)
                << ",\"avg_level\":" << (v.alive ? v.level / v.alive : 0) << ",\"roles\":{";
            for (size_t i = 0; i < v.roles.size(); ++i)
            {
                if (i)
                    out << ',';
                String(out, RoleName(static_cast<SocialRole>(i)));
                out << ':' << v.roles[i];
            }
            out << "},\"actions\":{";
            for (size_t i = 0; i < v.actions.size(); ++i)
            {
                if (i)
                    out << ',';
                String(out, ActionName(static_cast<SocialAction>(i)));
                out << ':' << v.actions[i];
            }
            out << "}}";
        }
        out << "],\"npcs\":[";
        comma = false;
        for (const auto& n : npcs_)
        {
            if (comma)
                out << ',';
            comma = true;
            const auto& a = n->social;
            const bool loaded = chunks_.count({n->pos.cx, n->pos.cy}) != 0;
            out << "{\"id\":\"" << n->id << "\",\"name\":";
            String(out, std::string(a.native ? "주민 " : "잔향 ") + std::to_string(n->id));
            out << ",\"native\":" << a.native << ",\"status\":";
            String(out, a.health <= 0 ? "dead" : (loaded || a.journey) ? "active" : "dormant");
            out << ",\"loaded\":" << loaded;
            out << ",\"role\":";
            String(out, RoleName(a.role));
            out << ",\"action\":";
            String(out, ActionName(a.action));
            out << ",\"goal\":";
            String(out, GoalName(a.ambition));
            out << ",\"village_id\":";
            if (villages.count(VillageKey({a.home.cx, a.home.cy})))
                String(out, KeyText(VillageKey({a.home.cx, a.home.cy})));
            else
                out << "null";
            out << ",\"level\":" << a.level << ",\"experience\":" << a.experience
                << ",\"next_experience\":" << (a.level < 20 ? 20 + a.level * 10 : 0)
                << ",\"health\":" << a.health << ",\"max_health\":" << CitizenMaxHealth(a)
                << ",\"damage\":" << CitizenDamage(a) << ",\"hunger\":" << Number(a.hunger)
                << ",\"fatigue\":" << Number(a.fatigue) << ",\"food\":" << a.inventory.food
                << ",\"coins\":" << a.inventory.coins << ",\"materials\":" << a.materials
                << ",\"expeditions\":" << a.expeditions
                << ",\"goal_seconds\":" << Number(a.goalTime) << ",\"moving\":" << a.hasGoal
                << ",\"position\":";
            Location(out, n->pos);
            out << ",\"preference\":";
            String(out, TendencyName(a.preference));
            out << ",\"house_id\":" << a.house << ",\"journey\":" << a.journey
                << ",\"journey_village\":";
            if (a.journey)
                String(out,
                       KeyText(a.journey == 2 ? VillageKey({a.home.cx, a.home.cy})
                                              : a.journeyVillage));
            else
                out << "null";
            out << ",\"known_villages\":" << a.knowledge.size() << ",\"housing\":";
            if (a.house >= 0)
                Location(out, HousePosition(VillageKey({a.home.cx, a.home.cy}), a.house));
            else
                out << "null";
            out << ",\"known_settlements\":[";
            bool firstReport = true;
            for (const auto& report : a.knowledge)
            {
                if (!firstReport)
                    out << ',';
                firstReport = false;
                out << "{\"id\":";
                String(out, KeyText(report.first));
                out << ",\"tendency\":";
                String(out, TendencyName(report.second.tendency));
                out << ",\"observed\":" << Number(report.second.observed) << '}';
            }
            out << ']';
            out << ",\"home\":";
            Location(out, a.home);
            out << ",\"move_target\":";
            if (a.hasGoal)
                Location(out, a.goal);
            else
                out << "null";
            out << '}';
        }
        out << "],\"monsters\":[";
        comma = false;
        for (const auto& e : farming_.enemies)
        {
            if (e->hp <= 0)
                continue;
            if (comma)
                out << ',';
            comma = true;
            out << "{\"id\":\"" << e->worldId << "\",\"boss\":" << e->boss
                << ",\"health\":" << e->hp
                << ",\"loaded\":" << (chunks_.count({e->pos.cx, e->pos.cy}) != 0)
                << ",\"attacking\":" << (e->attack > 0) << ",\"position\":";
            Location(out, e->pos);
            out << '}';
        }
        out << "],\"events\":[";
        size_t index = 0;
        for (auto it = society_.events.rbegin(); it != society_.events.rend() && index < 30;
             ++it, ++index)
        {
            if (index)
                out << ',';
            out << "{\"id\":\"" << it->id << "\",\"time\":" << Number(it->time)
                << ",\"actor_id\":\"" << it->actor << "\",\"region\":";
            String(out, KeyText(it->region));
            out << ",\"message\":";
            String(out, it->text);
            out << '}';
        }
        out << "]}";
        return out.str();
    }
} // namespace ash
