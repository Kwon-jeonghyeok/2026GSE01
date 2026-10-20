#include "stdafx.h"
#include "Game.h"
#include <algorithm>
#include <cmath>

namespace ash
{
    void Game::ChangeRelation(NPCActor& npc, std::uint64_t other, int delta)
    {
        int& value = npc.social.relations[other];
        const int before = value;
        value = std::max(-100, std::min(100, value + delta));
        SocialEventLog("relation=" + std::to_string(before) + "->" + std::to_string(value),
                       npc.id,
                       other,
                       npc.pos);
    }

    bool Game::TradeFood(NPCActor* buyer, NPCActor* seller)
    {
        if (buyer == seller || (buyer && buyer->social.health <= 0) ||
            (seller && seller->social.health <= 0))
            return false;
        const Position& a = buyer ? buyer->pos : player_;
        const Position& b = seller ? seller->pos : player_;
        if (std::hypot(DX(a, b), DY(a, b)) > SocietyConfig::InteractionRange || !ClearShot(a, b))
            return false;
        auto dislikes = [](const NPCActor* n, std::uint64_t id)
        {
            if (!n)
                return false;
            auto it = n->social.relations.find(id);
            return it != n->social.relations.end() && it->second <= -20;
        };
        if (dislikes(buyer, seller ? seller->id : 0) || dislikes(seller, buyer ? buyer->id : 0))
            return false;
        Inventory& buy = buyer ? buyer->social.inventory : society_.player;
        Inventory& sell = seller ? seller->social.inventory : society_.player;
        if (sell.food < 1 || buy.coins < SocietyConfig::FoodPrice ||
            buy.food >= SocietyConfig::MaxStock ||
            sell.coins > SocietyConfig::MaxStock - SocietyConfig::FoodPrice)
            return false;
        --sell.food;
        ++buy.food;
        buy.coins -= SocietyConfig::FoodPrice;
        sell.coins += SocietyConfig::FoodPrice;
        SocialEventLog(
            "trade food_buyer=" + std::to_string(buy.food - 1) + "->" + std::to_string(buy.food) +
                " food_seller=" + std::to_string(sell.food + 1) + "->" + std::to_string(sell.food) +
                " coin_buyer=" + std::to_string(buy.coins + SocietyConfig::FoodPrice) + "->" +
                std::to_string(buy.coins) +
                " coin_seller=" + std::to_string(sell.coins - SocietyConfig::FoodPrice) + "->" +
                std::to_string(sell.coins),
            buyer ? buyer->id : 0,
            seller ? seller->id : 0,
            a);
        if (buyer)
            ChangeRelation(*buyer, seller ? seller->id : 0, SocietyConfig::TradeRelation);
        if (seller)
            ChangeRelation(*seller, buyer ? buyer->id : 0, SocietyConfig::TradeRelation);
        if (!buyer || !seller)
        {
            NPCActor* other = buyer ? buyer : seller;
            if (society_.time - other->social.lastTradeScore >= SocietyConfig::TradeScoreSeconds)
            {
                EvaluateLife("trade", other->id, other->pos);
                other->social.lastTradeScore = society_.time;
            }
        }
        for (auto* person : {buyer, seller})
            if (person && society_.time - person->social.lastExperienceTrade >= 30)
            {
                GainCitizenExperience(*person, 2);
                person->social.lastExperienceTrade = society_.time;
            }
        return true;
    }

    void Game::DamageCitizen(NPCActor& npc, std::uint64_t attacker, int damage, const char* cause)
    {
        if (npc.social.health <= 0)
            return;
        const int old = npc.social.health;
        npc.social.health = std::max(0, old - damage);
        SocialEventLog(std::string(cause) + " hp=" + std::to_string(old) + "->" +
                           std::to_string(npc.social.health),
                       attacker,
                       npc.id,
                       npc.pos);
        if (attacker != npc.id && !(attacker & (std::uint64_t(1) << 63)))
            ChangeRelation(npc, attacker, SocietyConfig::AttackRelation);
        if (!npc.social.health)
        {
            npc.social.hasGoal = npc.social.hasWaypoint = false;
            npc.social.journey = 0;
            npc.social.reservedHouse = -1;
            npc.social.journeyPath.clear();
            npc.social.target = 0;
            SetSocialAction(npc, SocialAction::Dead);
            SocialEventLog("citizen_died", attacker, npc.id, npc.pos);
            for (auto& other : npcs_)
                if (other->social.target == npc.id)
                {
                    other->social.target = 0;
                    other->social.hasGoal = other->social.hasWaypoint = false;
                    other->social.decision = 0;
                }
            if (talking_ >= 0 && npcs_[talking_].get() == &npc)
            {
                dialogOpen_ = false;
                talking_ = -1;
            }
        }
    }

    void Game::AttackCitizen(NPCActor& npc, int damage)
    {
        if (npc.social.health <= 0)
            return;
        if (society_.time - npc.social.lastAttackScore >= SocietyConfig::AttackScoreSeconds)
        {
            EvaluateLife("attack", npc.id, npc.pos);
            npc.social.lastAttackScore = society_.time;
        }
        DamageCitizen(npc, 0, damage);
        for (auto& guard : npcs_)
            if (guard->social.health > 0 && guard->social.role == SocialRole::Guard &&
                std::hypot(DX(guard->pos, npc.pos), DY(guard->pos, npc.pos)) < 8 &&
                ClearShot(guard->pos, npc.pos))
                ChangeRelation(*guard, 0, -20);
        message_ = "주민을 공격했습니다. 이 생의 행동이 기록되고 목격한 경비가 대응합니다.";
    }

    void Game::CitizenAction(int action)
    {
        if (!dialogOpen_ || talking_ < 0 || talking_ >= static_cast<int>(npcs_.size()))
            return;
        auto& n = *npcs_[talking_];
        if (n.social.health <= 0 ||
            std::hypot(DX(n.pos, player_), DY(n.pos, player_)) > SocietyConfig::InteractionRange ||
            !ClearShot(player_, n.pos))
        {
            speech_ = "상대가 너무 멀리 있거나 길이 막혔습니다. 살아 있는 주민에게 다가가세요.";
            return;
        }
        if (action == 4 || action == 5)
            speech_ = TradeFood(action == 4 ? nullptr : &n, action == 4 ? &n : nullptr)
                          ? "거래를 마쳤습니다. 식량 1개와 동전 1개를 교환했습니다."
                          : "거래할 수 없습니다. 물자와 동전, 상대와의 관계를 확인해 보세요.";
        else if (action == 7)
        {
            if (n.social.inventory.food <= 0 || society_.player.food >= SocietyConfig::MaxStock)
            {
                speech_ = "가져갈 식량이 없거나 더 이상 소지할 수 없습니다.";
                return;
            }
            --n.social.inventory.food;
            ++society_.player.food;
            SocialEventLog("loot victim_food=" + std::to_string(n.social.inventory.food + 1) +
                               "->" + std::to_string(n.social.inventory.food) +
                               " player_food=" + std::to_string(society_.player.food - 1) + "->" +
                               std::to_string(society_.player.food),
                           0,
                           n.id,
                           n.pos);
            EvaluateLife("loot", n.id, n.pos);
            ChangeRelation(n, 0, SocietyConfig::LootRelation);
            speech_ = "식량을 빼앗았습니다. 가까운 경비가 목격했다면 당신에게 맞설 것입니다.";
        }
        if (action == 7)
        {
            for (auto& guard : npcs_)
                if (guard->social.health > 0 && guard->social.role == SocialRole::Guard &&
                    std::hypot(DX(guard->pos, n.pos), DY(guard->pos, n.pos)) < 8 &&
                    ClearShot(guard->pos, n.pos))
                    ChangeRelation(*guard, 0, -20);
            dialogOpen_ = false;
            talking_ = -1;
            message_ = speech_;
            ClearInput();
        }
        Save();
    }
} // namespace ash
