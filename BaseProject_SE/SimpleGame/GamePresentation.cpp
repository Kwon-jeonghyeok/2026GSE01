#include "stdafx.h"
#include "Game.h"
#include "GameActors.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>
#include <iomanip>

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
        if (e.boss)
        {
            r.Polygon({{p.x - 24, p.y - 14},
                       {p.x - 28, p.y - 56},
                       {p.x, p.y - 72},
                       {p.x + 28, p.y - 56},
                       {p.x + 24, p.y - 14}},
                      Color(.24f, .12f, .18f));
        }
        Person(r, p, e.boss ? Color(.5f, .2f, .25f) : Color(.29f, .14f, .20f), false, true);
        float maxHP = e.boss ? 450.f : 24.f;
        r.Rect(p.x - 20, p.y - 57, 40, 3, Color(.15f, .12f, .13f));
        r.Rect(p.x - 20, p.y - 57, 40 * e.hp / maxHP, 3, Color(.8f, .3f, .3f));
        if (e.boss)
            r.Text(p.x - 56, p.y - 79, "HOLLOW WARDEN", Color(.95f, .5f, .38f));
        enemyAttackAnim_ = oldAttack;
        enemyHurtAnim_ = oldHurt;
        enemyFacingSide_ = oldFacing;
    }

    void Game::DrawFarmingHUD(Renderer& r)
    {
        const Color gold(.88f, .69f, .36f), ink(.8f, .83f, .8f);
        r.Rect(24, 103, 510, 97, Color(.04f, .06f, .07f, .94f));
        r.Text(38, 124, "LEVEL 1 / THE ASHEN APPROACH", gold);
        std::ostringstream stats;
        stats << "LV " << farming_.level << "   XP " << farming_.xp << "/" << NextXP()
              << "   WAND +" << farming_.weapon << "   SHARDS " << farming_.shards;
        r.Text(38, 145, stats.str(), ink);
        std::ostringstream combat;
        combat << "DMG " << ProjectileDamage() << "   CD " << std::fixed << std::setprecision(2)
               << FireCooldown() << "s   RANGE 8   AUTO " << (autoFire_ ? "ON" : "OFF");
        r.Text(38, 165, combat.str(), ink);
        r.Rect(38, 179, 475, 4, Color(.16f, .22f, .22f));
        r.Rect(38, 179, 475.f * farming_.xp / NextXP(), 4, Color(.35f, .7f, 1.f));
        std::string objective;
        if (farming_.cleared)
            objective = "COMPLETE - Boss defeated. Free exploration continues.";
        else if (farming_.level < 5)
            objective = "Reach level 5 to awaken the boss at the world center. [N] New game";
        else
            objective = "The Warden is hunting you without a distance limit. [N] New game";
        r.Text(28, float(r.Height() - 23), objective, gold);
        if (farming_.bossSpawned && !farming_.cleared)
        {
            for (const auto& eHandle : farming_.enemies)
            {
                const auto& e = *eHandle;
                if (e.boss && e.hp > 0)
                {
                    Point q = Project(e.pos, r);
                    if (q.x < 0 || q.x > r.Width() || q.y < 90 || q.y > r.Height() - 100)
                    {
                        q.x = std::max(560.f, std::min(float(r.Width() - 150), q.x));
                        q.y = std::max(225.f, std::min(float(r.Height() - 130), q.y));
                        r.Text(q.x - 30, q.y, "BOSS APPROACHING", Color(1, .4f, .3f));
                    }
                    r.Rect(28, 210, 300, 5, Color(.2f, .13f, .13f));
                    r.Rect(28, 210, 300.f * e.hp / 450.f, 5, Color(.8f, .25f, .28f));
                }
            }
        }
        if (levelFlash_ > 0)
            r.Text(float(r.Width() / 2 - 45), 230, "LEVEL UP", Color(1, .85f, .45f), true);
    }

    void Game::DrawHUD(Renderer& r)
    { // Letterbox-like panels retain a quiet, readable field of play.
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
            const auto& n = *npcs_[talking_];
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
