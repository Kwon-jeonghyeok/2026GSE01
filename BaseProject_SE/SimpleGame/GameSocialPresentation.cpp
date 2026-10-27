#include "stdafx.h"
#include "Game.h"
#include "GameUI.h"
#include <algorithm>
#include <sstream>
#include <iomanip>

namespace ash
{
    namespace
    {
        std::string PersonName(std::uint64_t id)
        {
            if (!id)
                return "여행자";
            if (id & (std::uint64_t(1) << 63))
                return "그림자";
            return "주민 " + std::to_string(id);
        }

        std::string Value(const std::string& text, const std::string& key)
        {
            auto start = text.find(key + "=");
            if (start == std::string::npos)
                return {};
            start += key.size() + 1;
            auto end = text.find(' ', start);
            std::string result = text.substr(start, end == std::string::npos ? end : end - start);
            auto arrow = result.find("->");
            if (arrow != std::string::npos)
                result.replace(arrow, 2, " → ");
            return result;
        }

        std::string EventDescription(const SocialEvent& event)
        {
            const auto& t = event.text;
            const std::string who = PersonName(event.actor), target = PersonName(event.target);
            if (t.find("life_relations_transferred ") == 0)
                return "이전 생의 관계가 잔향 " + Value(t, "successor") +
                       "에게 이어졌습니다. 새 생의 관계는 초기화됩니다.";
            if (t.find("citizen_goal goal=") == 0)
                return who + " · 새 목표: " + t.substr(18, t.find(" village=") - 18);
            if (t.find("citizen_level") == 0)
                return who + "이 " + Value(t, "level") + "레벨로 성장했습니다.";
            if (t.find("expedition_found") == 0)
                return who + "이 탐험지에서 자재 " + Value(t, "materials") + "개를 확보했습니다.";
            if (t == "expedition_return")
                return who + "이 마을로 귀환했습니다.";
            if (t == "expedition_aborted")
                return who + "이 보급이나 경로 문제로 탐험을 중단하고 돌아갑니다.";
            if (t.find("village_deposit") == 0)
                return who + "이 마을 창고에 자재 " + Value(t, "materials") + "개를 기부했습니다.";
            if (t.find("village_build") == 0)
                return who + "이 마을 시설을 건설했습니다. 진행 " + Value(t, "progress");
            if (t.find("village_level") == 0)
                return "마을 (" + std::to_string(event.region.first) + ", " +
                       std::to_string(event.region.second) + ")이 " + Value(t, "level") +
                       "단계로 발전했습니다.";
            if (t == "npc_information")
                return who + "이 다른 주민과 만나 마을 정보를 나누었습니다.";
            if (t.find("letter_sent") == 0)
                return "마을에서 편지를 보냈습니다.";
            if (t.find("letter_delivered") == 0)
                return "편지가 도착해 마을 정보가 전해졌습니다.";
            if (t == "courier_depart")
                return who + "이 다른 마을로 편지를 전하러 출발했습니다.";
            if (t.find("courier_arrived") == 0)
                return "전령이 도착해 주민들에게 마을 소식을 전했습니다.";
            if (t.find("courier_returned") == 0)
                return "전령이 돌아와 새로운 소식을 전했습니다.";
            if (t.find("migration_depart") == 0)
                return who + "이 생존 성향에 맞는 마을로 이주를 시작했습니다.";
            if (t == "migration_arrived")
                return who + "이 새 마을에 도착해 개인 주택에 입주했습니다.";
            if (t.find("migrant_information") == 0)
                return "이주자가 이전 마을의 소식을 전했습니다.";
            if (t.find("settlement_ready") == 0)
                return "큰 마을의 주택과 주민 배치가 완료되었습니다.";
            if (t == "settlement_layout_migrated")
                return "기존 주민 기록을 일곱 마을 구조로 이전했습니다.";
            if (t == "village_created")
                return "새로운 마을을 발견했습니다.";
            if (t.find("resident_created") == 0)
                return who + "이 마을에 자리 잡았습니다.";
            if (t.find("successor_created") == 0)
                return "생애 " + std::to_string(event.life) + "의 흔적에서 잔향 " +
                       std::to_string(event.actor) + "이 태어났습니다.";
            if (t.find("evaluation") == 0)
                return "삶에 새겨진 선택 · 의로움 " + Value(t, "good") + " / 해로움 " +
                       Value(t, "harm");
            if (t.find("trade ") == 0)
                return who + " ↔ " + target + " · 식량과 동전을 교환했습니다.";
            if (t.find("produce ") == 0)
                return who + " · 식량을 생산했습니다. " + Value(t, "food");
            if (t.find("consume ") == 0)
                return who + " · 끼니를 해결했습니다. 허기 " + Value(t, "hunger");
            if (t.find("relation=") == 0)
                return who + " → " + target + " · 관계 " + Value(t, "relation");
            if (t.find("raid ") == 0 || t.find("loot ") == 0)
                return who + "이 " + target + "의 식량을 빼앗았습니다.";
            if (t.find("citizen_died") == 0)
                return target + "의 삶이 끝났습니다.";
            if (t.find("guard_response") == 0)
                return who + "이 여행자를 제지했습니다. 생명 " + Value(t, "player_hp");
            if (t.find("guard_hit_monster") == 0)
                return who + "이 그림자에 맞섰습니다. 적 생명 " + Value(t, "hp");
            if (t.find("monster_retaliation") == 0)
                return target + "이 그림자의 반격을 받았습니다. 생명 " + Value(t, "hp");
            if (t.find("starvation") == 0)
                return target + "이 굶주리고 있습니다. 생명 " + Value(t, "hp");
            if (t.find("assault") == 0)
                return who + "이 " + target + "을 공격했습니다. 생명 " + Value(t, "hp");
            if (t.find("state=") == 0)
            {
                std::string states = t.substr(6);
                const char* old[] = {
                    "REST", "WALK", "WORK", "TRADE", "FLEE", "FIGHT", "EAT", "DEAD"};
                for (int i = 0; i < 8; ++i)
                {
                    size_t at = 0;
                    while ((at = states.find(old[i], at)) != std::string::npos)
                    {
                        states.replace(at,
                                       std::string(old[i]).size(),
                                       ActionName(static_cast<SocialAction>(i)));
                        at += std::string(ActionName(static_cast<SocialAction>(i))).size();
                    }
                }
                auto arrow = states.find("->");
                if (arrow != std::string::npos)
                    states.replace(arrow, 2, " → ");
                return who + " · " + states;
            }
            return who + "의 새로운 소식이 기록되었습니다.";
        }
    } // namespace

    void Game::DrawSocietyHUD(Renderer& r)
    {
        const auto& life = society_.life;
        ui::Panel(r, 20, 185, 302, 151);
        r.Text(36, 211, "생애 " + std::to_string(life.id) + " · 남겨질 흔적", ui::Gold());
        r.Text(36, 239, "의로움 " + std::to_string(life.good), Color(.55f, .77f, .66f));
        r.Text(178, 239, "해로움 " + std::to_string(life.harm), Color(.85f, .46f, .39f));
        r.Rect(36, 251, 270, 1, Color(.23f, .3f, .27f));
        r.Text(36, 276, std::string("계승할 성향 · ") + RoleName(InheritedRole(life)), ui::Ink());
        r.Text(36,
               301,
               "식량 " + std::to_string(society_.player.food) + "   동전 " +
                   std::to_string(society_.player.coins),
               ui::Muted());
        r.Text(36,
               324,
               "불씨 " + std::to_string(relics_) + "   강화 조각 " +
                   std::to_string(farming_.shards),
               ui::Muted());
        if (!journal_)
            return;
        r.Rect(0, 0, float(r.Width()), float(r.Height()), Color(0, 0, 0, .65f));
        const float x = 48, y = 56, width = float(r.Width() - 96), height = float(r.Height() - 112);
        ui::Panel(r, x, y, width, height);
        r.Text(x + 26, y + 40, "여정의 기록", ui::Gold(), true);
        r.Text(x + 26,
               y + 71,
               "생애 " + std::to_string(life.id) + "   의로움 " + std::to_string(life.good) +
                   "   해로움 " + std::to_string(life.harm) + "   계승 · " +
                   RoleName(InheritedRole(life)),
               ui::Ink());
        r.Text(x + 26,
               y + 98,
               "지나온 삶 " + std::to_string(society_.history.size()) + "   주민과 잔향의 기록 " +
                   std::to_string(npcs_.size()) +
                   (society_.villages.count(VillageKey({player_.cx, player_.cy}))
                        ? "   마을 단계 " + std::to_string(VillageLevel({player_.cx, player_.cy}))
                        : "   황야"),
               ui::Muted());
        const int rows = std::max(1, int((height - 232) / 28));
        const int pages = std::max(1, (int(society_.events.size()) + rows - 1) / rows);
        socialJournalPage_ = std::max(0, std::min(pages - 1, socialJournalPage_));
        r.Rect(x + 24, y + 114, width - 48, 1, ui::Gold());
        r.Text(x + 26, y + 139, "세계의 소식", ui::Gold());
        for (int row = 0; row < rows; ++row)
        {
            const int index = int(society_.events.size()) - 1 - socialJournalPage_ * rows - row;
            if (index < 0)
                break;
            const auto& event = society_.events[index];
            float baseline = y + 170 + row * 28.f;
            if (row % 2 == 0)
                r.Rect(x + 20, baseline - 20, width - 40, 27, Color(.085f, .115f, .11f));
            r.Text(x + 28, baseline, "#" + std::to_string(event.id), ui::Muted());
            r.Text(x + 105, baseline, r.FitText(EventDescription(event), width - 135), ui::Ink());
        }
        r.Text(x + 26,
               y + height - 67,
               "T 자동 공격 · V 점프 · N 새 세계 · K 생애 종료 (기록 창을 닫은 뒤)",
               ui::Muted());
        r.Text(x + 26,
               y + height - 43,
               "F1 후처리 · F2 빛 번짐 · F3 주변부 음영 · F4 주변부 흐림 · F5 초기화 · [ ] 노출",
               ui::Muted());
        r.Text(x + 26,
               y + height - 18,
               "[,] 최근 소식   [.] 이전 소식     " + std::to_string(socialJournalPage_ + 1) +
                   " / " + std::to_string(pages) + "     J / ESC 닫기",
               ui::Gold());
    }
} // namespace ash
