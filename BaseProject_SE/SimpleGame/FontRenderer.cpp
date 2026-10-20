#include "stdafx.h"
#include "FontRenderer.h"
#include "Renderer.h"
#include <windows.h>
#include <map>
#include <algorithm>
#include <cstddef>
#pragma comment(lib, "gdi32.lib")

namespace
{
    std::wstring Decode(const std::string& text)
    {
        if (text.empty())
            return {};
        int count =
            MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring result(count, L' ');
        if (count)
            MultiByteToWideChar(
                CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], count);
        // Hangul is in the BMP; unsupported supplementary characters become one visible box.
        std::wstring clean;
        for (size_t i = 0; i < result.size(); ++i)
        {
            wchar_t c = result[i];
            if (c >= 0xD800 && c <= 0xDBFF)
            {
                if (i + 1 < result.size() && result[i + 1] >= 0xDC00 && result[i + 1] <= 0xDFFF)
                    ++i;
                c = 0x25A1;
            }
            else if (c >= 0xDC00 && c <= 0xDFFF)
                c = 0x25A1;
            clean += c;
        }
        return clean;
    }

    std::string Encode(const std::wstring& text)
    {
        if (text.empty())
            return {};
        int count = WideCharToMultiByte(
            CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(count, ' ');
        if (count)
            WideCharToMultiByte(CP_UTF8,
                                0,
                                text.data(),
                                static_cast<int>(text.size()),
                                &result[0],
                                count,
                                nullptr,
                                nullptr);
        return result;
    }
} // namespace

struct FontRenderer::Impl
{
    static constexpr int AtlasSize = 2048, CellSize = 40, Cells = AtlasSize / CellSize;

    struct Glyph
    {
        int page = -1, advance = 0, left = 0, top = 0, width = 0, height = 0;
        float u = 0, v = 0;
    };

    struct Vertex
    {
        float x, y, u, v;
    };

    HDC dc = nullptr;
    HFONT fonts[2] = {};
    HGDIOBJ original = nullptr;
    GLuint program = 0, buffer = 0;
    GLint tint = -1, source = -1;
    std::map<unsigned, Glyph> glyphs;
    std::vector<GLuint> pages;
    std::vector<Vertex> vertices;
    int nextCell = Cells * Cells;

    explicit Impl(GLuint shader) : program(shader)
    {
        dc = CreateCompatibleDC(nullptr);
        for (int i = 0; i < 2; ++i)
            fonts[i] = CreateFontW(i ? -24 : -16,
                                   0,
                                   0,
                                   0,
                                   i ? FW_SEMIBOLD : FW_NORMAL,
                                   FALSE,
                                   FALSE,
                                   FALSE,
                                   HANGEUL_CHARSET,
                                   OUT_TT_PRECIS,
                                   CLIP_DEFAULT_PRECIS,
                                   ANTIALIASED_QUALITY,
                                   DEFAULT_PITCH,
                                   L"Malgun Gothic");
        if (dc && fonts[0])
            original = SelectObject(dc, fonts[0]);
        glGenBuffers(1, &buffer);
        if (program)
        {
            tint = glGetUniformLocation(program, "tint");
            source = glGetUniformLocation(program, "atlas");
        }
        vertices.reserve(6144);
        GLint textureLimit = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &textureLimit);
        if (textureLimit >= AtlasSize)
        {
            Get(L'?', false);
            Get(L'?', true);
        }
    }

    ~Impl()
    {
        if (dc && original)
            SelectObject(dc, original);
        for (auto font : fonts)
            if (font)
                DeleteObject(font);
        if (dc)
            DeleteDC(dc);
        for (auto texture : pages)
            glDeleteTextures(1, &texture);
        if (buffer)
            glDeleteBuffers(1, &buffer);
    }

    Glyph Get(wchar_t c, bool large)
    {
        unsigned key = unsigned(c) * 2 + (large ? 1 : 0);
        auto found = glyphs.find(key);
        if (found != glyphs.end())
            return found->second;
        Glyph g;
        if (!dc || !fonts[large ? 1 : 0])
            return g;
        SelectObject(dc, fonts[large ? 1 : 0]);
        MAT2 matrix = {};
        matrix.eM11.value = matrix.eM22.value = 1;
        GLYPHMETRICS metrics = {};
        DWORD bytes = GetGlyphOutlineW(dc, c, GGO_GRAY8_BITMAP, &metrics, 0, nullptr, &matrix);
        if (bytes == GDI_ERROR)
        {
            if (c != L'?')
                return Get(L'?', large);
            g.advance = large ? 14 : 9;
            return g;
        }
        g.advance = metrics.gmCellIncX;
        g.left = metrics.gmptGlyphOrigin.x;
        g.top = metrics.gmptGlyphOrigin.y;
        g.width = metrics.gmBlackBoxX;
        g.height = metrics.gmBlackBoxY;
        if (bytes && g.width > 0 && g.height > 0 && g.width <= CellSize - 2 &&
            g.height <= CellSize - 2)
        {
            if (nextCell == Cells * Cells)
            {
                // Bounded atlas storage. New pages never invalidate already cached UVs.
                if (pages.size() >= 8)
                    return Get(L'?', large);
                GLuint texture = 0;
                glGenTextures(1, &texture);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                std::vector<unsigned char> empty(AtlasSize * AtlasSize, 0);
                glTexImage2D(GL_TEXTURE_2D,
                             0,
                             GL_ALPHA,
                             AtlasSize,
                             AtlasSize,
                             0,
                             GL_ALPHA,
                             GL_UNSIGNED_BYTE,
                             empty.data());
                pages.push_back(texture);
                nextCell = 0;
            }
            std::vector<unsigned char> bitmap(bytes);
            if (GetGlyphOutlineW(
                    dc, c, GGO_GRAY8_BITMAP, &metrics, bytes, bitmap.data(), &matrix) == GDI_ERROR)
                return g;
            const int stride = (g.width + 3) & ~3;
            std::vector<unsigned char> alpha(g.width * g.height);
            for (int y = 0; y < g.height; ++y)
                for (int x = 0; x < g.width; ++x)
                    alpha[y * g.width + x] = static_cast<unsigned char>(
                        std::min(255, int(bitmap[y * stride + x]) * 255 / 64));
            const int x = (nextCell % Cells) * CellSize + 1, y = (nextCell / Cells) * CellSize + 1;
            ++nextCell;
            g.page = static_cast<int>(pages.size()) - 1;
            g.u = float(x) / AtlasSize;
            g.v = float(y) / AtlasSize;
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, pages[g.page]);
            GLint alignment = 4;
            glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexSubImage2D(GL_TEXTURE_2D,
                            0,
                            x,
                            y,
                            g.width,
                            g.height,
                            GL_ALPHA,
                            GL_UNSIGNED_BYTE,
                            alpha.data());
            glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        glyphs.emplace(key, g);
        return g;
    }
};

FontRenderer::FontRenderer(GLuint program) : impl_(new Impl(program))
{
}

FontRenderer::~FontRenderer() = default;

bool FontRenderer::Ready() const
{
    return impl_->program && impl_->buffer && impl_->dc && impl_->fonts[0] && impl_->fonts[1] &&
           impl_->tint >= 0 && impl_->source >= 0 && !impl_->pages.empty();
}

float FontRenderer::Width(const std::string& text, bool large)
{
    float width = 0, line = 0;
    for (wchar_t c : Decode(text))
    {
        if (c == L'\n')
        {
            width = std::max(width, line);
            line = 0;
        }
        else
            line += impl_->Get(c, large).advance;
    }
    return std::max(width, line);
}

std::vector<std::string> FontRenderer::Wrap(const std::string& text, float width, bool large)
{
    std::vector<std::string> lines;
    std::wstring line;
    float used = 0;
    for (wchar_t c : Decode(text))
    {
        const float advance = c == L'\n' ? 0.f : float(impl_->Get(c, large).advance);
        if (c == L'\n' || (!line.empty() && used + advance > width))
        {
            lines.push_back(Encode(line));
            line.clear();
            used = 0;
        }
        if (c != L'\n' && !(line.empty() && c == L' '))
        {
            line += c;
            used += advance;
        }
    }
    if (!line.empty() || lines.empty())
        lines.push_back(Encode(line));
    return lines;
}

std::string FontRenderer::Fit(const std::string& text, float width, bool large)
{
    if (Width(text, large) <= width)
        return text;
    std::wstring line;
    float used = 0, suffix = Width("...", large);
    if (suffix > width)
        return {};
    for (wchar_t c : Decode(text))
    {
        const float advance = float(impl_->Get(c, large).advance);
        if (c == L'\n' || used + advance + suffix > width)
            break;
        line += c;
        used += advance;
    }
    return Encode(line) + "...";
}

FontRenderer::Stats
FontRenderer::Draw(float x, float baseline, const std::string& text, Color color, bool large)
{
    Stats stats;
    auto& f = *impl_;
    if (!Ready())
        return stats;
    // Cache the fallback before filling the atlas, so a full atlas cannot recurse on itself.
    f.Get(L'?', large);
    glUseProgram(f.program);
    glUniform4f(f.tint, color.r, color.g, color.b, color.a);
    glUniform1i(f.source, 0);
    glActiveTexture(GL_TEXTURE0);
    glClientActiveTexture(GL_TEXTURE0);
    glBindBuffer(GL_ARRAY_BUFFER, f.buffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, sizeof(Impl::Vertex), nullptr);
    glTexCoordPointer(2,
                      GL_FLOAT,
                      sizeof(Impl::Vertex),
                      reinterpret_cast<const void*>(offsetof(Impl::Vertex, u)));
    int page = -1;
    auto flush = [&]()
    {
        if (f.vertices.empty())
            return;
        glBindTexture(GL_TEXTURE_2D, f.pages[page]);
        const size_t bytes = f.vertices.size() * sizeof(Impl::Vertex);
        glBufferData(GL_ARRAY_BUFFER, bytes, f.vertices.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(f.vertices.size()));
        ++stats.calls;
        stats.bytes += bytes;
        f.vertices.clear();
    };
    float pen = x;
    for (wchar_t c : Decode(text))
    {
        if (c == L'\n')
        {
            pen = x;
            baseline += large ? 32 : 23;
            continue;
        }
        auto g = f.Get(c, large);
        if (g.page >= 0)
        {
            if (page != g.page || f.vertices.size() >= 6144)
                flush();
            page = g.page;
            const float left = pen + g.left, top = baseline - g.top, right = left + g.width,
                        bottom = top + g.height;
            const float u2 = g.u + float(g.width) / Impl::AtlasSize,
                        v2 = g.v + float(g.height) / Impl::AtlasSize;
            f.vertices.insert(f.vertices.end(),
                              {{left, top, g.u, g.v},
                               {right, top, u2, g.v},
                               {right, bottom, u2, v2},
                               {left, top, g.u, g.v},
                               {right, bottom, u2, v2},
                               {left, bottom, g.u, v2}});
        }
        pen += g.advance;
    }
    flush();
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    return stats;
}
