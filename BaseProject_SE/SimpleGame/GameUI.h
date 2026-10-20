#pragma once
#include "Renderer.h"
#include <algorithm>

namespace ash
{
    namespace ui
    {
        inline Color Gold()
        {
            return Color(.78f, .64f, .39f);
        }

        inline Color Ink()
        {
            return Color(.9f, .88f, .79f);
        }

        inline Color Muted()
        {
            return Color(.55f, .65f, .61f);
        }

        inline void Panel(Renderer& r, float x, float y, float w, float h)
        {
            r.Rect(x + 4, y + 5, w, h, Color(0, 0, 0, .35f));
            r.Rect(x, y, w, h, Color(.045f, .065f, .067f, .97f));
            r.Rect(x, y, w, 1, Gold());
            r.Rect(x, y + h - 1, w, 1, Color(.35f, .31f, .22f));
            r.Rect(x, y, 1, h, Color(.35f, .31f, .22f));
            r.Rect(x + w - 1, y, 1, h, Color(.35f, .31f, .22f));
            for (float corner : {x, x + w - 9})
            {
                r.Rect(corner, y, 9, 3, Gold());
                r.Rect(corner, y + h - 3, 9, 3, Gold());
            }
        }

        inline void
        Bar(Renderer& r, float x, float y, float w, float h, float fraction, Color color)
        {
            r.Rect(x, y, w, h, Color(.015f, .025f, .03f));
            const float fill = (w - 4) * std::max(0.f, std::min(1.f, fraction));
            r.Rect(x + 2, y + 2, fill, h - 4, color);
            r.Rect(x + 2, y + 2, fill, 2, Color(1, 1, 1, .16f));
        }

        inline void Center(
            Renderer& r, float x, float y, const std::string& text, Color color, bool large = false)
        {
            r.Text(x - r.TextWidth(text, large) * .5f, y, text, color, large);
        }

        inline void
        Choice(Renderer& r, float x, float y, float w, const std::string& text, bool danger = false)
        {
            r.Rect(x, y, w, 34, danger ? Color(.23f, .105f, .105f) : Color(.105f, .145f, .14f));
            r.Rect(x, y, 3, 34, danger ? Color(.75f, .33f, .27f) : Gold());
            r.Text(x + 12, y + 23, r.FitText(text, w - 22), danger ? Color(1, .64f, .52f) : Ink());
        }
    } // namespace ui
} // namespace ash
