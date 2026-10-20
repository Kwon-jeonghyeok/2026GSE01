#include "stdafx.h"
#include "Game.h"
#include <cmath>
#include <set>

namespace ash
{
    namespace
    {
        void WriteReports(std::ostream& s, const std::map<Key, VillageReport>& reports)
        {
            s << reports.size() << '\n';
            for (const auto& r : reports)
                s << r.first.first << ' ' << r.first.second << ' ' << r.second.tendency << ' '
                  << r.second.level << ' ' << r.second.population << ' ' << r.second.observed
                  << '\n';
        }

        bool ReadReports(std::istream& s,
                         std::map<Key, VillageReport>& reports,
                         const SocietyState& state)
        {
            size_t count = 0;
            if (!(s >> count) || count > 7)
                return false;
            for (size_t i = 0; i < count; ++i)
            {
                Key key;
                VillageReport report;
                if (!(s >> key.first >> key.second >> report.tendency >> report.level >>
                      report.population >> report.observed) ||
                    !state.villages.count(key) || report.tendency < 0 || report.tendency > 6 ||
                    report.level < 1 || report.level > 5 || report.population < 0 ||
                    report.population > 1000000 || !std::isfinite(report.observed) ||
                    report.observed < 0 || report.observed > state.time ||
                    !reports.emplace(key, report).second)
                    return false;
            }
            return true;
        }

        bool Clock(double n, double high)
        {
            return std::isfinite(n) && n >= 0 && n <= high;
        }
    } // namespace

    void Game::SaveSettlements(std::ostream& s) const
    {
        s << "SETTLEMENTS 1\n"
          << society_.settlementLayout << ' ' << society_.nextLetter << ' ' << society_.networkClock
          << '\n';
        s << society_.villages.size() << '\n';
        for (const auto& key : society_.villages)
        {
            const auto& v = society_.development.at(key);
            s << key.first << ' ' << key.second << ' ' << v.tendency << ' ' << v.postClock << ' '
              << v.courierClock << ' ' << v.dispatch << '\n';
        }
        s << npcs_.size() << '\n';
        for (const auto& n : npcs_)
        {
            const auto& a = n->social;
            s << n->id << ' ' << a.preference << ' ' << a.house << ' ' << a.journey << ' '
              << a.reservedHouse << ' ' << a.journeyVillage.first << ' ' << a.journeyVillage.second
              << ' ' << a.migrationDelay << '\n';
            WriteReports(s, a.knowledge);
            WriteReports(s, a.cargo);
        }
        s << society_.letters.size() << '\n';
        for (const auto& l : society_.letters)
        {
            s << l.id << ' ' << l.from.first << ' ' << l.from.second << ' ' << l.to.first << ' '
              << l.to.second << ' ' << l.remaining << '\n';
            WriteReports(s, l.reports);
        }
    }

    bool Game::LoadSettlements(std::istream& s,
                               SocietyState& state,
                               std::vector<std::shared_ptr<NPCActor>>& people)
    {
        std::string magic;
        int version = 0;
        size_t count = 0;
        if (!(s >> magic >> version) || magic != "SETTLEMENTS" || version != 1 ||
            !(s >> state.settlementLayout >> state.nextLetter >> state.networkClock) ||
            state.settlementLayout != 1 || !state.nextLetter || !Clock(state.networkClock, 6) ||
            !(s >> count) || count != 7 || state.villages.size() != 7)
            return false;
        std::set<Key> seen;
        for (size_t i = 0; i < count; ++i)
        {
            Key key;
            int tendency;
            double post, courier;
            unsigned dispatch;
            if (!(s >> key.first >> key.second >> tendency >> post >> courier >> dispatch) ||
                !state.villages.count(key) || tendency < 0 || tendency > 6 || !Clock(post, 35) ||
                !Clock(courier, 90) || !seen.insert(key).second)
                return false;
            auto& v = state.development[key];
            v.tendency = tendency;
            v.postClock = post;
            v.courierClock = courier;
            v.dispatch = dispatch;
        }
        if (!(s >> count) || count != people.size())
            return false;
        std::set<std::pair<Key, int>> houses;
        for (auto& n : people)
        {
            auto& a = n->social;
            std::uint64_t id = 0;
            if (!(s >> id >> a.preference >> a.house >> a.journey >> a.reservedHouse >>
                  a.journeyVillage.first >> a.journeyVillage.second >> a.migrationDelay) ||
                id != n->id || a.preference < 0 || a.preference > 6 || a.house < 0 ||
                a.house >= SocietyConfig::HouseCapacity || a.journey < 0 || a.journey > 3 ||
                !state.villages.count(a.journeyVillage) || !Clock(a.migrationDelay, 180) ||
                a.reservedHouse < -1 || a.reservedHouse >= SocietyConfig::HouseCapacity ||
                !ReadReports(s, a.knowledge, state) || !ReadReports(s, a.cargo, state))
                return false;
            const Key home = VillageKey({a.home.cx, a.home.cy});
            const auto expected = HousePosition(home, a.house, true);
            if (!state.villages.count(home) || a.home.cx != expected.cx ||
                a.home.cy != expected.cy || std::abs(a.home.x - expected.x) > .00001 ||
                std::abs(a.home.y - expected.y) > .00001)
                return false;
            if (a.health > 0 && !houses.insert({home, a.house}).second)
                return false;
            if (a.journey == 3)
            {
                if (a.reservedHouse < 0 || a.journeyVillage == home)
                    return false;
            }
            else if (a.reservedHouse != -1)
                return false;
        }
        for (const auto& n : people)
            if (n->social.health > 0 && n->social.journey == 3 &&
                !houses.insert({n->social.journeyVillage, n->social.reservedHouse}).second)
                return false;
        if (!(s >> count) || count > 64)
            return false;
        std::set<std::uint64_t> ids;
        for (size_t i = 0; i < count; ++i)
        {
            VillageLetter l;
            if (!(s >> l.id >> l.from.first >> l.from.second >> l.to.first >> l.to.second >>
                  l.remaining) ||
                !l.id || l.id >= state.nextLetter || !ids.insert(l.id).second ||
                !state.villages.count(l.from) || !state.villages.count(l.to) || l.from == l.to ||
                !Clock(l.remaining, 600) || !ReadReports(s, l.reports, state))
                return false;
            state.letters.push_back(std::move(l));
        }
        return true;
    }
} // namespace ash
