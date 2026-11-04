#include "stdafx.h"
#include "Game.h"
#include "GameActors.h"
#include "GameUI.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>
#include <iomanip>

namespace ash
{
    int Game::MaxHealth() const
    {
        return 100;
    }

    int Game::ProjectileDamage() const
    {
        return 10 + farming_.upgrades[3] * 2;
    }

    int Game::NextXP() const
    {
        return 70 + (farming_.level - 1) * 35;
    }

    double Game::FireCooldown() const
    {
        return .85 / (1 + farming_.upgrades[2] * .12);
    }

    void Game::GainXP(int amount)
    {
        if (farming_.level >= 30)
            return;
        farming_.xp += amount;
        while (farming_.level < 30 && farming_.xp >= NextXP())
        {
            farming_.xp -= NextXP();
            ++farming_.level;
            ++farming_.pendingUpgrades;
            levelFlash_ = 1.4;
            message_ =
                "레벨이 올랐습니다! 새로운 힘을 선택하세요.";
        }
        if (farming_.level == 30)
            farming_.xp = 0;
    }

    void Game::UpgradeWeapon()
    {
        if (farming_.pendingUpgrades > 0 || dialogOpen_ || journal_ || hurtAnim_ > 0)
            return;
        if (farming_.level >= 30)
        {
            message_ = "최대 레벨에 도달했습니다.";
            return;
        }
        const auto altar = Landmark({player_.cx, player_.cy});
        if (std::hypot(DX(altar, player_), DY(altar, player_)) > 2.5)
        {
            message_ = "빛나는 제단에 다가가 [U]를 눌러 레벨을 올리세요.";
            return;
        }
        int cost = 4 + farming_.weapon * 3;
        if (farming_.shards < cost)
        {
            message_ = "필요한 강화 조각: " + std::to_string(cost) +
                       "개. 그림자를 처치하고 전리품을 모으세요.";
            return;
        }
        farming_.shards -= cost;
        ++farming_.weapon;
        GainXP(NextXP()-farming_.xp);
        interactAnim_ = .8;
        FaceToward(altar);
        message_ = "제단의 축복으로 1레벨 올랐습니다.";
        Save();
    }

    void Game::FireProjectile(bool manual)
    {
        if (playerActor_ && !scene_.IsActive(playerActor_->Id()))
            return;
        if (farming_.pendingUpgrades > 0 || shotCooldown_ > 0 || interactAnim_ > 0 || hurtAnim_ > 0 || dialogOpen_ || journal_)
            return;
        const Position* target = nullptr;
        double nearest = 8.0;
        for (const auto& eHandle : farming_.enemies)
        {
            const auto& e = *eHandle;

            if (e.hp <= 0 || (e.Id() && !scene_.IsActive(e.Id())))
                continue;
            double d = std::hypot(DX(e.pos, player_), DY(e.pos, player_));
            if (d < nearest && ClearShot(player_, e.pos))
            {
                nearest = d;
                target = &e.pos;
            }
        }
        if (manual)
            for (const auto& npc : npcs_)
            {
                if (npc->social.health <= 0 || !chunks_.count({npc->pos.cx, npc->pos.cy}) ||
                    (npc->Id() && !scene_.IsActive(npc->Id())))
                    continue;
                const double distance = std::hypot(DX(npc->pos, player_), DY(npc->pos, player_));
                if (distance < nearest && ClearShot(player_, npc->pos))
                {
                    nearest = distance;
                    target = &npc->pos;
                }
            }
        if (!target || nearest < .001)
            return;
        FaceToward(*target);
        ProjectileActor shot;
        shot.pos = player_;
        shot.vx = DX(*target, player_) / nearest * 12;
        shot.vy = DY(*target, player_) / nearest * 12;
        shot.damage = ProjectileDamage();
        shot.manual = manual;
        for (int i=0; i<=farming_.upgrades[0]; ++i)
        {
            auto extra = shot;
            const double angle = (i-farming_.upgrades[0]*.5)*.12;
            extra.vx = shot.vx*std::cos(angle)-shot.vy*std::sin(angle);
            extra.vy = shot.vx*std::sin(angle)+shot.vy*std::cos(angle);
            if (Hash(++shotSerial_, farming_.seed)%100 < unsigned(5+farming_.upgrades[5]*5))
                extra.damage = int(extra.damage*(1.5+farming_.upgrades[6]*.2));
            projectiles_.push_back(std::make_shared<ProjectileActor>(extra));
        }
        shotCooldown_ = FireCooldown();
        attackFlash_ = .42;
        attackPending_ = false;
    }

    void Game::Defeat(EnemyActor& e, bool playerCredit)
    {
        if (e.defeatRecorded)
            return;
        e.defeatRecorded = true;
        e.hp = 0;
        if (!playerCredit)
            return;
        EvaluateLife("kill", e.worldId, e.pos);
        ++kills_;
        if (traits_.courage < 1000000)
            ++traits_.courage;
        GainXP(e.boss ? 150 : 12);
        auto drop = [&](LootKind kind, int amount, double offset)
        {
            LootActor item;
            item.pos = e.pos;
            Position offsetPos = e.pos;
            offsetPos.x += offset;
            Normalize(offsetPos);
            if (Tile(offsetPos) == 0)
                item.pos = offsetPos;
            item.kind = kind;
            item.amount = amount;
            farming_.loot.push_back(std::make_shared<LootActor>(item));
        };
        drop(LootKind::Soul, e.boss ? 200 : 18, 0);
        drop(LootKind::Shard, e.boss ? 12 : 1, .25);
        if (e.boss || kills_ % 3 == 0)
            drop(LootKind::Health, e.boss ? 60 : 25, -.25);
        if (e.boss)
        {
            farming_.cleared = true;
            message_ = "공허의 파수꾼을 쓰러뜨렸습니다. 보상을 거두고 새로운 땅으로 향하세요.";
        }
    }

    void Game::BeginUpgrade()
    {
        ClearInput();
        dialogOpen_ = journal_ = mapOpen_ = false;
        upgradeChoices_.clear();
        const int caps[] = {4,3,6,6,5,5,5};
        for (int i=0;i<7;++i)
            if (farming_.upgrades[i]<caps[i]) upgradeChoices_.push_back(i);
        const auto salt = farming_.level*31-farming_.pendingUpgrades;
        std::sort(upgradeChoices_.begin(), upgradeChoices_.end(), [&](int a,int b)
        {
            return Hash(a+salt,farming_.seed)<Hash(b+salt,farming_.seed);
        });
        if (upgradeChoices_.size()>3) upgradeChoices_.resize(3);
        if (upgradeChoices_.empty()) farming_.pendingUpgrades = 0;
        upgradeIntro_ = .7;
        upgradeTimer_ = 10;
        upgradeDeadline_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(10700);
    }

    void Game::SelectUpgrade(int index)
    {
        if (index<0 || index>=int(upgradeChoices_.size())) return;
        ++farming_.upgrades[upgradeChoices_[index]];
        --farming_.pendingUpgrades;
        upgradeChoices_.clear();
        ClearInput();
        message_ = farming_.upgrades[1] > 0 ? "새로운 힘을 얻었습니다. 이동 중 [R]로 대시하세요." : "새로운 힘을 얻었습니다. 전투를 재개합니다.";
        Save();
    }

    void Game::DrawUpgrade(Renderer& r)
    {
        if (farming_.pendingUpgrades<=0) return;
        if (upgradeIntro_>0 || upgradeChoices_.empty())
        {
            auto q = Project(player_,r);
            const float pulse = float(1-upgradeIntro_/.7);
            r.Ellipse(q.x,q.y-20,30+pulse*65,45+pulse*80,Color(1,.75f,.2f,.35f));
            ui::Center(r,r.Width()*.5f,180,"레벨 상승!",ui::Gold(),true);
            return;
        }
        const char* names[] = {"다중발사","대시","공격 속도","공격력","이동 속도","치명타 확률","치명타 피해량"};
        const char* descriptions[] = {"발사체 +1 · 최대 5발","R 이동 대시 · 재사용 시간 감소","공격 속도 +12%","공격력 +2","이동 속도 +8%","치명타 확률 +5%p","치명타 배율 +20%p"};
        const int caps[] = {4,3,6,6,5,5,5};
        r.Rect(0,0,float(r.Width()),float(r.Height()),Color(0,0,0,.75f));
        ui::Center(r,r.Width()*.5f,170,"새로운 힘을 선택하세요",ui::Gold(),true);
        ui::Center(r,r.Width()*.5f,205,std::to_string(int(std::ceil(upgradeTimer_)))+"초 · 숫자 1 / 2 / 3 · 시간 초과 시 왼쪽 자동 선택",ui::Muted());
        const float width = 260, left = r.Width()*.5f-upgradeChoices_.size()*140;
        for (size_t i=0;i<upgradeChoices_.size();++i)
        {
            const int id = upgradeChoices_[i];
            const float x = left+float(i)*280;
            ui::Panel(r,x,250,width,185);
            ui::Center(r,x+130,285,"["+std::to_string(i+1)+"] "+names[id],ui::Gold(),true);
            ui::Center(r,x+130,330,descriptions[id],ui::Muted());
            ui::Center(r,x+130,385,std::to_string(farming_.upgrades[id]+1)+" / "+std::to_string(caps[id]),ui::Gold());
        }
    }
} // namespace ash
