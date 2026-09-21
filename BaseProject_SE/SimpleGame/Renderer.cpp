#include "stdafx.h"
#include "Renderer.h"
#include "Dependencies/freeglut.h"
#include <cmath>
#include <iostream>
#include <fstream>
#include <sstream>
#include <cstddef>
#include <algorithm>
#pragma comment(lib, "opengl32.lib")

namespace
{

    std::string ReadShader(const wchar_t* name)
    {
        wchar_t executable[32768] = {};
        DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
        if (length == 0 || length >= 32768)
        {
            std::cerr << "Cannot resolve shader directory.\n";
            return {};
        }
        std::wstring path(executable, length);
        path = path.substr(0, path.find_last_of(L"\\/")) + L"\\Shaders\\" + name;
        std::ifstream input(path.c_str(), std::ios::binary);
        if (!input)
        {
            std::wcerr << L"Shader not found: " << path << L'\n';
            return {};
        }
        std::ostringstream contents;
        contents << input.rdbuf();
        std::string text = contents.str();
        if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
            text.erase(0, 3);
        return text;
    }

    GLuint Shader(GLenum type, const char* source)
    {
        GLuint shader = glCreateShader(type);
        if (!shader)
            return 0;
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok)
        {
            char log[2048] = {};
            glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
            std::cerr << "Post-process shader: " << log << '\n';
            glDeleteShader(shader);
            return 0;
        }
        return shader;
    }

    GLuint Program(const wchar_t* vertexFile, const wchar_t* fragmentFile)
    {
        const auto vs = ReadShader(vertexFile), fs = ReadShader(fragmentFile);
        if (vs.empty() || fs.empty())
            return 0;
        std::wclog << L"Loading shaders: " << vertexFile << L" / " << fragmentFile << L'\n';
        GLuint v = Shader(GL_VERTEX_SHADER, vs.c_str()), f = Shader(GL_FRAGMENT_SHADER, fs.c_str());
        if (!v || !f)
        {
            if (v)
                glDeleteShader(v);
            if (f)
                glDeleteShader(f);
            return 0;
        }
        GLuint p = glCreateProgram();
        if (p)
        {
            glAttachShader(p, v);
            glAttachShader(p, f);
            glLinkProgram(p);
        }
        glDeleteShader(v);
        glDeleteShader(f);
        if (!p)
            return 0;
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[2048] = {};
            glGetProgramInfoLog(p, sizeof(log), nullptr, log);
            std::cerr << "Post-process program: " << log << '\n';
            glDeleteProgram(p);
            return 0;
        }
        return p;
    }

    float Clamp(float v, float lo, float hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }
} // namespace

Renderer::Renderer(int w, int h) : width_(w > 0 ? w : 1), height_(h > 0 ? h : 1)
{
    CreatePrimitives();
    supported_ = (GLEW_VERSION_3_0 || GLEW_ARB_framebuffer_object) &&
                 (GLEW_VERSION_3_0 || GLEW_ARB_texture_float);
    if (supported_)
    {
        sceneProgram_ = Program(L"Scene.vs", L"Scene.fs");
        filterProgram_ = Program(L"Fullscreen.vs", L"Filter.fs");
        compositeProgram_ = Program(L"Fullscreen.vs", L"Composite.fs");
        supported_ = sceneProgram_ && filterProgram_ && compositeProgram_;
    }
    if (supported_)
        CreateTargets();
    if (!ready_)
        std::cerr << "HDR unavailable: using original direct renderer.\n";
}

Renderer::~Renderer()
{
    ReleaseMeshes();
    ReleaseTargets();
    if (sceneProgram_)
        glDeleteProgram(sceneProgram_);
    if (filterProgram_)
        glDeleteProgram(filterProgram_);
    if (compositeProgram_)
        glDeleteProgram(compositeProgram_);
}

void Renderer::ReleaseTargets()
{
    // All resources must be released while the GLUT context is still alive.
    if (framebuffers_[0])
        glDeleteFramebuffers(5, framebuffers_);
    if (textures_[0])
        glDeleteTextures(5, textures_);
    for (int i = 0; i < 5; ++i)
    {
        framebuffers_[i] = 0;
        textures_[i] = 0;
    }
    ready_ = false;
}

void Renderer::CreateTargets()
{
    ReleaseTargets();
    if (!supported_)
        return;
    GLint limit = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
    if (width_ > limit || height_ > limit)
        return;
    glGenFramebuffers(5, framebuffers_);
    glGenTextures(5, textures_);
    const int halfW = (width_ + 1) / 2, halfH = (height_ + 1) / 2;
    bool complete = true;
    for (int i = 0; i < 5; ++i)
    {
        glBindTexture(GL_TEXTURE_2D, textures_[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,
                     0,
                     GL_RGBA16F,
                     i == 0 ? width_ : halfW,
                     i == 0 ? height_ : halfH,
                     0,
                     GL_RGBA,
                     GL_FLOAT,
                     nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffers_[i]);
        glFramebufferTexture2D(
            GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures_[i], 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            complete = false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDrawBuffer(GL_BACK);
    if (!complete)
    {
        ReleaseTargets();
        std::cerr << "HDR framebuffer creation failed; using direct rendering.\n";
    }
    else
        ready_ = true;
}

void Renderer::Resize(int w, int h)
{
    w = w > 0 ? w : 1;
    h = h > 0 ? h : 1;
    if (w == width_ && h == height_)
        return;
    width_ = w;
    height_ = h;
    CreateTargets();
}

void Renderer::Begin()
{
    frameDrawCalls_ = 0;
    drawingScene_ = ready_ && effects_.enabled;
    if (supported_)
        glBindFramebuffer(GL_FRAMEBUFFER, drawingScene_ ? framebuffers_[0] : 0);
    glViewport(0, 0, width_, height_);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_TEXTURE_2D);
    if (GLEW_VERSION_3_0 || GLEW_ARB_framebuffer_sRGB || GLEW_EXT_framebuffer_sRGB)
        glDisable(GL_FRAMEBUFFER_SRGB);
    if (drawingScene_)
        glClearColor(std::pow(.055f, 2.2f), std::pow(.075f, 2.2f), std::pow(.087f, 2.2f), 1);
    else
        glClearColor(.055f, .075f, .087f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(drawingScene_ ? sceneProgram_ : 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, width_, height_, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void Renderer::SetColor(Color c)
{
    if (drawingScene_)
        glUniform4f(glGetUniformLocation(sceneProgram_, "color"), c.r, c.g, c.b, c.a);
    else
        glColor4f(c.r, c.g, c.b, c.a);
}

void Renderer::ScreenQuad()
{
    DrawMesh(screen_, 0, 0);
}

void Renderer::Filter(GLuint source, int destination, float dx, float dy, int mode)
{
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffers_[destination]);
    glViewport(0, 0, (width_ + 1) / 2, (height_ + 1) / 2);
    glUseProgram(filterProgram_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, source);
    glUniform1i(glGetUniformLocation(filterProgram_, "source"), 0);
    glUniform2f(glGetUniformLocation(filterProgram_, "stepUV"), dx, dy);
    glUniform1i(glGetUniformLocation(filterProgram_, "mode"), mode);
    glUniform1f(glGetUniformLocation(filterProgram_, "threshold"),
                Clamp(effects_.bloomThreshold, 0, 20));
    ScreenQuad();
}

void Renderer::EndScene()
{
    if (!drawingScene_)
        return;
    glDisable(GL_BLEND);
    const float dx = 1.f / ((width_ + 1) / 2), dy = 1.f / ((height_ + 1) / 2);
    Filter(textures_[0], 1, 1.f / width_, 1.f / height_, 0);
    Filter(textures_[1], 2, dx * 2, 0, 2);
    Filter(textures_[2], 3, 0, dy * 2, 2); // Preserve blurred scene for the edge mask.
    Filter(textures_[0], 1, 1.f / width_, 1.f / height_, 1);
    Filter(textures_[1], 2, dx * 3, 0, 2);
    Filter(textures_[2], 4, 0, dy * 3, 2); // Preserve bloom separately from scene blur.
    // A second separable pass smooths the glow without drawing translucent discs.
    Filter(textures_[4], 1, dx * 2, 0, 2);
    Filter(textures_[1], 4, 0, dy * 2, 2);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDrawBuffer(GL_BACK);
    glViewport(0, 0, width_, height_);
    glUseProgram(compositeProgram_);
    const GLuint input[] = {textures_[0], textures_[3], textures_[4]};
    const char* names[] = {"scene", "blurred", "bloom"};
    for (int i = 0; i < 3; ++i)
    {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, input[i]);
        glUniform1i(glGetUniformLocation(compositeProgram_, names[i]), i);
    }
    glUniform1f(glGetUniformLocation(compositeProgram_, "exposure"),
                Clamp(effects_.exposure, .1f, 5));
    glUniform1f(glGetUniformLocation(compositeProgram_, "bloomStrength"),
                Clamp(effects_.bloomStrength, 0, 3));
    glUniform1f(glGetUniformLocation(compositeProgram_, "vignetteStrength"),
                Clamp(effects_.vignetteStrength, 0, .95f));
    glUniform1f(glGetUniformLocation(compositeProgram_, "edgeBlurStrength"),
                Clamp(effects_.edgeBlurStrength, 0, 1));
    ScreenQuad();
    for (int i = 2; i >= 0; --i)
    {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glUseProgram(0);
    drawingScene_ = false;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

Renderer::Mesh Renderer::CreateMesh(const std::vector<MeshVertex>& vertices)
{
    Mesh mesh;
    mesh.count = static_cast<GLsizei>(vertices.size());
    glGenBuffers(1, &mesh.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    glBufferData(
        GL_ARRAY_BUFFER, vertices.size() * sizeof(MeshVertex), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return mesh;
}

void Renderer::CreatePrimitives()
{
    rectangle_ = CreateMesh({{0, 0, 0, 0}, {1, 0, 1, 0}, {1, 1, 1, 1}, {0, 1, 0, 1}});
    screen_ = CreateMesh({{-1, -1, 0, 0}, {1, -1, 1, 0}, {1, 1, 1, 1}, {-1, 1, 0, 1}});
    std::vector<MeshVertex> vertices = {{0, 0, .5f, .5f}};
    for (int i = 0; i <= 32; ++i)
    {
        float angle = i * 6.2831853f / 32;
        float x = std::cos(angle), y = std::sin(angle);
        vertices.push_back({x, y, x * .5f + .5f, y * .5f + .5f});
    }
    circle_ = CreateMesh(vertices);
}

void Renderer::ReleaseMeshes()
{
    for (auto* mesh : {&rectangle_, &circle_, &screen_})
    {
        if (mesh->buffer)
            glDeleteBuffers(1, &mesh->buffer);
        *mesh = Mesh{};
    }
    for (auto& entry : polygonCache_)
        glDeleteBuffers(1, &entry.second.buffer);
    polygonCache_.clear();
}

void Renderer::DrawMesh(const Mesh& mesh, float x, float y, float sx, float sy)
{
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glTranslatef(x, y, 0);
    glScalef(sx, sy, 1);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, sizeof(MeshVertex), nullptr);
    glTexCoordPointer(
        2, GL_FLOAT, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, u)));
    glDrawArrays(GL_TRIANGLE_FAN, 0, mesh.count);
    ++frameDrawCalls_; // Count actual draw submission, including post-processing and UI meshes.
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glPopMatrix();
}

void Renderer::Polygon(const std::vector<Point>& points, Color color)
{
    if (points.size() < 3)
        return;
    // Cache local geometry, not screen position or color. Camera translation does not define a
    // mesh.
    std::vector<float> key;
    key.reserve(points.size() * 2);
    for (const auto& point : points)
    {
        key.push_back(point.x - points[0].x);
        key.push_back(point.y - points[0].y);
    }
    auto found = polygonCache_.find(key);
    if (found == polygonCache_.end())
    {
        // Animated, continuously changing silhouettes must not grow GPU memory without bound.
        if (polygonCache_.size() >= 512)
        {
            auto oldest = std::min_element(polygonCache_.begin(),
                                           polygonCache_.end(),
                                           [](const auto& a, const auto& b)
                                           {
                                               return a.second.lastUsed < b.second.lastUsed;
                                           });
            glDeleteBuffers(1, &oldest->second.buffer);
            polygonCache_.erase(oldest);
        }
        std::vector<MeshVertex> vertices;
        for (size_t i = 0; i < key.size(); i += 2)
            vertices.push_back({key[i], key[i + 1], 0, 0});
        found = polygonCache_.emplace(std::move(key), CreateMesh(vertices)).first;
    }
    found->second.lastUsed = ++meshClock_;
    SetColor(color);
    DrawMesh(found->second, points[0].x, points[0].y);
}

void Renderer::Rect(float x, float y, float w, float h, Color color)
{
    SetColor(color);
    DrawMesh(rectangle_, x, y, w, h);
}

void Renderer::Ellipse(float x, float y, float rx, float ry, Color color)
{
    SetColor(color);
    DrawMesh(circle_, x, y, rx, ry);
}

void Renderer::Text(float x, float y, const std::string& s, Color c, bool large)
{
    // GLUT bitmap text uses the fixed pipeline, including labels inside the HDR scene.
    if (drawingScene_)
    {
        glUseProgram(0);
        c.r = std::pow(c.r, 2.2f);
        c.g = std::pow(c.g, 2.2f);
        c.b = std::pow(c.b, 2.2f);
    }
    glColor4f(c.r, c.g, c.b, c.a);
    glRasterPos2f(x, y);
    for (unsigned char ch : s)
        glutBitmapCharacter(large ? GLUT_BITMAP_HELVETICA_18 : GLUT_BITMAP_HELVETICA_12, ch);
    if (drawingScene_)
        glUseProgram(sceneProgram_);
}

void Renderer::DrawSolidRect(float x, float y, float, float s, float r, float g, float b, float a)
{
    Rect(width_ * .5f + x - s * .5f, height_ * .5f - y - s * .5f, s, s, Color(r, g, b, a));
}
