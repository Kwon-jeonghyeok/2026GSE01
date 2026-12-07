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
    namespace
    {
        const Color Gold(.88f, .69f, .36f);

        std::string Number(std::uint64_t n)
        {
            return std::to_string(n);
        }

    } // namespace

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

    void Game::DrawFarmingEnemy(Renderer& r, const EnemyActor& e)
    {
        Point p = Project(e.pos, r);
        // Reuse the same pose animation with per-enemy timers.
        const auto oldAttack = enemyAttackAnim_, oldHurt = enemyHurtAnim_;
        const auto oldFacing = enemyFacingSide_;
        enemyAttackAnim_ = e.attack;
        if (e.boss)
        {
            // Stretch boss anticipation to one second, then play the slash and recovery.
            enemyAttackAnim_ =
                e.attack > .45 ? .75 * (1 - (1.45 - e.attack) / 3) : e.attack / .45 * .5;
        }
        enemyHurtAnim_ = e.hurt;
        enemyFacingSide_ = e.facing;
        if (!DrawMonsterArt(r, e, e.pos))
        {
            if (e.boss)
                r.Polygon({{p.x - 24, p.y - 14},
                           {p.x - 28, p.y - 56},
                           {p.x, p.y - 72},
                           {p.x + 28, p.y - 56},
                           {p.x + 24, p.y - 14}},
                          Color(.24f, .12f, .18f));
            Person(r, p, e.boss ? Color(.5f, .2f, .25f) : Color(.29f, .14f, .20f), false, true);
        }
        float maxHP = e.boss ? 450.f : 24.f;
        r.Rect(p.x - 20, p.y - 57, 40, 3, Color(.15f, .12f, .13f));
        r.Rect(p.x - 20, p.y - 57, 40 * e.hp / maxHP, 3, Color(.8f, .3f, .3f));
        if (e.boss)
            r.Text(p.x - 56, p.y - 79, "공허의 파수꾼", Color(.95f, .5f, .38f));
        enemyAttackAnim_ = oldAttack;
        enemyHurtAnim_ = oldHurt;
        enemyFacingSide_ = oldFacing;
    }

    void Game::DrawFarmingHUD(Renderer& r)
    {
        ui::Panel(r, 20, 20, 302, 151);
        r.Polygon({{42, 38}, {58, 54}, {42, 70}, {26, 54}}, ui::Gold());
        ui::Center(r, 42, 60, std::to_string(farming_.level), Color(.08f, .1f, .1f));
        r.Text(72, 48, "잔광의 여행자", ui::Ink(), true);
        r.Text(72,
               72,
               "생명 " + std::to_string(hp_) + " / " + std::to_string(MaxHealth()),
               ui::Muted());
        ui::Bar(r, 36, 82, 270, 17, float(hp_) / MaxHealth(), Color(.62f, .22f, .19f));
        ui::Bar(r, 36, 106, 270, 7, float(farming_.xp) / NextXP(), Color(.38f, .63f, .61f));
        r.Text(36,
               135,
               "경험 " + std::to_string(farming_.xp) + " / " + std::to_string(NextXP()) +
                   "   제단 축복 " + std::to_string(farming_.weapon),
               ui::Ink());
        r.Text(36,
               157,
               "공격 " + std::to_string(ProjectileDamage()) + "   자동 공격 " +
                   (autoFire_ ? "켜짐" : "꺼짐"),
               ui::Muted());
        if (farming_.bossSpawned && !farming_.cleared)
            for (const auto& enemy : farming_.enemies)
                if (enemy->boss && enemy->hp > 0)
                {
                    const float x = r.Width() * .5f - 150;
                    ui::Panel(r, x, 108, 300, 57);
                    ui::Center(r, x + 150, 132, "공허의 파수꾼", Color(.94f, .54f, .43f));
                    ui::Bar(r, x + 16, 142, 268, 9, enemy->hp / 450.f, Color(.64f, .19f, .22f));
                }
        if (levelFlash_ > 0)
            ui::Center(r, r.Width() * .5f, 200, "새로운 힘을 얻었습니다", ui::Gold(), true);
    }

    void Game::DrawHUD(Renderer& r)
    {
        if (!settingsOpen_ && !dialogOpen_ && !journal_ && !mapOpen_ && !newGamePrompt_ &&
            farming_.pendingUpgrades == 0 && hurtAnim_ <= 0 && interactAnim_ <= 0)
        {
            const int target = NearbyInteractionNpc();
            if (target >= 0)
            {
                const Point anchor = Project(npcs_[target]->pos, r);
                const std::string prompt = "[E]를 눌러 상호작용";
                const float width = r.TextWidth(prompt) + 24;
                ui::Panel(r, anchor.x - width * .5f, anchor.y - 123, width, 27);
                ui::Center(r, anchor.x, anchor.y - 103, prompt, ui::Gold());
            }
        }
        DrawFarmingHUD(r);
        const float mapX = float(r.Width() - 206);
        ui::Panel(r, mapX, 20, 186, 216);
        ui::Center(r, mapX + 93, 47, "주변의 땅 [M]", ui::Gold());
        for (int y = -3; y <= 3; ++y)
            for (int x = -3; x <= 3; ++x)
            {
                DrawMapRegion(r,
                              {player_.cx + x, player_.cy + y},
                              mapX + 31 + (x + 3) * 18,
                              64 + (y + 3) * 18,
                              17);
            }
        ui::Center(r,
                   mapX + 93,
                   212,
                   std::to_string(player_.cx) + " · " + std::to_string(player_.cy),
                   ui::Muted());
        const float titleX = (322 + mapX) * .5f;
        ui::Center(r, titleX, 44, "재와 잔광", ui::Gold(), true);
        const std::string objective =
            farming_.cleared     ? "파수꾼이 쓰러졌습니다. 당신의 여정은 계속됩니다."
            : !farming_.bossSpawned ? "10레벨 · 전투 5분 후 파수꾼 등장"
                                 : "파수꾼이 당신의 흔적을 쫓고 있습니다.";
        ui::Center(r, titleX, 73, r.FitText(objective, mapX - 350), ui::Muted());

        const float bottom = float(r.Height() - 124);
        ui::Panel(r, 20, bottom, float(r.Width() - 40), 104);
        const auto notices = r.WrapText(message_, float(r.Width() - 78));
        for (size_t i = 0; i < notices.size() && i < 2; ++i)
            r.Text(38, bottom + 25 + float(i) * 22, notices[i], ui::Gold());
        const int dashRank = farming_.upgrades[1];
        const float remaining = float(dashCooldown_);
        std::ostringstream dash;
        dash << "대시  ";
        if (!dashRank)
            dash << "미습득";
        else if (remaining > 0)
            dash << std::fixed << std::setprecision(1) << remaining << "초";
        else
            dash << "준비 [R]";
        r.Text(38, bottom + 80, dash.str(), ui::Gold());
        if (dashRank)
            ui::Bar(r, 185, bottom + 69, 150, 10, 1 - remaining / (5.f - dashRank * .8f), ui::Gold());
        r.Text(r.Width() - 210.f, bottom + 80, "[Esc] 설정 · 능력치", ui::Muted());
        DrawSocietyHUD(r);
        if (dialogOpen_ && talking_ >= 0 && talking_ < static_cast<int>(npcs_.size()))
        {
            r.Rect(0, 0, float(r.Width()), float(r.Height()), Color(0, 0, 0, .46f));
            const float width = std::min(900.f, float(r.Width() - 64)),
                        x = (r.Width() - width) * .5f;
            const float top = float(r.Height() - 452);
            ui::Panel(r, x, top, width, 320);
            const auto& n = *npcs_[talking_];
            r.Text(x + 24,
                   top + 38,
                   std::string(n.social.native ? "주민 " : "잔향 ") + Number(n.id) + " · " +
                       RoleName(n.social.role) + " · " + TendencyName(n.social.preference) +
                       " 성향",
                   ui::Gold(),
                   true);
            const auto relation = n.social.relations.find(0);
            const int trust = relation == n.social.relations.end() ? 0 : relation->second;
            r.Text(x + 24,
                   top + 68,
                   "레벨 " + std::to_string(n.social.level) + " · " + ActionName(n.social.action) +
                       "   생명 " + std::to_string(n.social.health) + "   허기 " +
                       std::to_string(int(n.social.hunger)) + "   관계 " + std::to_string(trust),
                   ui::Muted());
            r.Rect(x + 24, top + 82, width - 48, 1, Color(.25f, .3f, .26f));
            const auto lines = r.WrapText(speech_, width - 56);
            for (size_t i = 0; i < lines.size() && i < 3; ++i)
                r.Text(x + 28,
                       top + 115 + float(i) * 24,
                       i == 2 && lines.size() > 3 ? r.FitText(lines[i] + " ...", width - 56)
                                                  : lines[i],
                       ui::Ink());
            r.Text(x + 24,
                   top + 194,
                   "식량 " + std::to_string(n.social.inventory.food) + "개 · 동전 " +
                       std::to_string(n.social.inventory.coins) + "개     식량 1개 = 동전 1개",
                   ui::Muted());
            const char* choices[] = {"1 기억을 묻는다",
                                     "2 소식을 묻는다",
                                     "3 불씨를 나눈다",
                                     "4 식량을 산다",
                                     "5 식량을 판다",
                                     "SPACE 공격 (대화 밖)",
                                     "7 식량을 빼앗는다",
                                     "E / ESC 대화 끝내기"};
            const float cell = (width - 64) / 4;
            for (int i = 0; i < 8; ++i)
                ui::Choice(r,
                           x + 20 + (i % 4) * (cell + 8),
                           top + 214 + (i / 4) * 43,
                           cell,
                           choices[i],
                           i == 6);
        }
        DrawWorldMap(r);
        if (newGamePrompt_)
        {
            r.Rect(0, 0, float(r.Width()), float(r.Height()), Color(0, 0, 0, .7f));
            float x = r.Width() * .5f - 280, y = r.Height() * .5f - 112;
            ui::Panel(r, x, y, 560, 224);
            ui::Center(r, x + 280, y + 46, "새로운 세계를 시작할까요?", ui::Gold(), true);
            r.Text(x + 28, y + 88, "성장과 소지품, 주민과 생애 기록이 초기화됩니다.", ui::Ink());
            r.Text(x + 28, y + 115, "현재 저장 파일은 백업으로 남습니다.", ui::Muted());
            ui::Choice(r, x + 28, y + 158, 235, "Y 새로운 세계로", true);
            ui::Choice(r, x + 277, y + 158, 255, "N / ESC 여정 계속하기");
        }
    }
    namespace
    {
        constexpr float MenuWidth = 650, MenuHeight = 430;
        constexpr float ExitX = 358, ExitY = 360, ButtonWidth = 240, ButtonHeight = 40;
    }

    void Game::ClickSettings(float x, float y, int width, int height, bool& quit)
    {
        if (!settingsOpen_)
            return;
        x -= (width - MenuWidth) * .5f;
        y -= (height - MenuHeight) * .5f;
        if (y < ExitY || y > ExitY + ButtonHeight)
            return;
        if (x >= ExitX && x <= ExitX + ButtonWidth)
            quit = true;
        else if (x >= 52 && x <= 52 + ButtonWidth)
        {
            settingsOpen_ = false;
            ClearInput();
        }
    }

    void Game::DrawSettings(Renderer& r)
    {
        const float x = (r.Width() - MenuWidth) * .5f;
        const float y = (r.Height() - MenuHeight) * .5f;
        r.Rect(0, 0, float(r.Width()), float(r.Height()), Color(0,0,0,.7f));
        ui::Panel(r, x, y, MenuWidth, MenuHeight);
        ui::Center(r, x + MenuWidth / 2, y + 40, "설정 · 일시정지", ui::Gold(), true);
        const auto& ranks = farming_.upgrades;
        std::ostringstream attack, movement;
        attack << "공격력 " << ProjectileDamage() << "   발사체 " << 1 + ranks[0]
               << "발   발사 간격 " << std::fixed << std::setprecision(2) << FireCooldown() << "초";
        movement << "이동 속도 " << std::fixed << std::setprecision(2)
                 << SocietyConfig::PlayerSpeed * (1 + ranks[4] * .08) << "   치명타 확률 "
                 << 5 + ranks[5] * 5 << "%   치명타 피해 " << 150 + ranks[6] * 20 << "%";
        r.Text(x+40,y+83,attack.str(),ui::Ink());
        r.Text(x+40,y+113,movement.str(),ui::Ink());
        r.Text(x+40,y+153,"조작법",ui::Gold(),true);
        const char* lines[] = {"WASD  이동     R  대시     V  점프", "Space  직접 발사     T  자동 공격 전환",
                               "E  대화·상호작용     U  제단 축복", "M  지도     J  기록     P  저장     N  새 게임",
                               "1~3  강화 선택     Esc  닫기"};
        for (int i = 0; i < 5; ++i)
            r.Text(x+40,y+185+i*30,lines[i],ui::Muted());
        ui::Panel(r,x+52,y+ExitY,ButtonWidth,ButtonHeight);
        ui::Center(r,x+52+ButtonWidth/2,y+ExitY+26,"계속하기",ui::Ink());
        ui::Panel(r,x+ExitX,y+ExitY,ButtonWidth,ButtonHeight);
        ui::Center(r,x+ExitX+ButtonWidth/2,y+ExitY+26,"저장 후 종료",ui::Gold());
    }
} // namespace ash
