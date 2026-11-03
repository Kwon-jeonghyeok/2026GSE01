#include "stdafx.h"
#include "Renderer.h"
#include "FontRenderer.h"
#include "ArtLibrary.h"
#include <windows.h>
#include <cmath>
#include <iostream>
#include <fstream>
#include <sstream>
#include <cstddef>
#include <algorithm>
#include <cstring>
#include <iomanip>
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
    textProgram_ = Program(L"Text.vs", L"Text.fs");
    font_.reset(new FontRenderer(textProgram_));
    InitializeDiagnostics();
    CreatePrimitives();
    instances_.reserve(BatchCapacity);
    expanded_.reserve(BatchCapacity * 3);
    glGenBuffers(1, &stream_);
    batchProgram_ = Program(L"Batch.vs", L"Instanced.fs");
    instancing_ = GLEW_VERSION_3_3 || (GLEW_ARB_draw_instanced && GLEW_ARB_instanced_arrays);
    if (instancing_)
    {
        instanceProgram_ = Program(L"Instanced.vs", L"Instanced.fs");
        instancing_ = instanceProgram_ != 0;
        if (instancing_)
        {
            const char* names[] = {"corner", "origin", "edge1", "edge2", "instanceColor"};
            for (int i = 0; i < 5; ++i)
            {
                attributes_[i] = glGetAttribLocation(instanceProgram_, names[i]);
                if (attributes_[i] < 0)
                    instancing_ = false;
            }
        }
    }
    std::cout << "[Renderer] batching=" << (instancing_ ? "triangle-instancing" : "CPU-stream")
              << '\n';
    events_ << "batching=" << (instancing_ ? "triangle-instancing" : "CPU-stream")
            << " capacity=" << BatchCapacity << '\n';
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
    art_.reset(new art::ArtLibrary(Program(L"Art.vs", L"Art.fs"),
                                   instancing_,
                                   [this](const std::string& line)
                                   {
                                       std::cout << line << '\n';
                                       events_ << line << '\n';
                                   }));
}

Renderer::~Renderer()
{
    art_.reset();
    font_.reset();
    if (textProgram_)
        glDeleteProgram(textProgram_);
    if (stream_)
        glDeleteBuffers(1, &stream_);
    if (instanceProgram_)
        glDeleteProgram(instanceProgram_);
    if (batchProgram_)
        glDeleteProgram(batchProgram_);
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
    // All resources must be released while the OpenGL context is still alive.
    if (artDepth_)
    {
        glDeleteRenderbuffers(1, &artDepth_);
        artDepth_ = 0;
    }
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
    glGenRenderbuffers(1, &artDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, artDepth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width_, height_);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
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
        if (i == 0)
            glFramebufferRenderbuffer(
                GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, artDepth_);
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
    if (art_)
        art_->BeginFrame();
    counters_ = Counters{};
    meshCreates_ = 0;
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
    glDepthMask(GL_TRUE);
    glClearDepth(1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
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
    ++counters_.post;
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
    Flush("scene");
    FlushArt();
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
    ++meshCreates_;
    Mesh mesh;
    mesh.vertices = vertices;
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
    rectangle_ = LoadPrimitive(L"rectangle-v1.mesh",
                               {{0, 0, 0, 0}, {1, 0, 1, 0}, {1, 1, 1, 1}, {0, 1, 0, 1}});
    screen_ = LoadPrimitive(L"screen-v1.mesh",
                            {{-1, -1, 0, 0}, {1, -1, 1, 0}, {1, 1, 1, 1}, {-1, 1, 0, 1}});
    std::vector<MeshVertex> vertices = {{0, 0, .5f, .5f}};
    for (int i = 0; i <= 32; ++i)
    {
        float angle = i * 6.2831853f / 32;
        float x = std::cos(angle), y = std::sin(angle);
        vertices.push_back({x, y, x * .5f + .5f, y * .5f + .5f});
    }
    circle_ = LoadPrimitive(L"circle32-v1.mesh", vertices);
    triangle_ = LoadPrimitive(L"triangle-v1.mesh", {{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0}});
}

void Renderer::ReleaseMeshes()
{
    for (auto* mesh : {&rectangle_, &circle_, &screen_, &triangle_})
    {
        if (mesh->buffer)
            glDeleteBuffers(1, &mesh->buffer);
        *mesh = Mesh{};
    }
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
    ++counters_.shapes;
    for (size_t i = 1; i + 1 < points.size(); ++i)
        QueueTriangle(points[0], points[i], points[i + 1], color);
}

void Renderer::Rect(float x, float y, float w, float h, Color color)
{
    QueueMesh(rectangle_, x, y, w, h, color);
}

void Renderer::Ellipse(float x, float y, float rx, float ry, Color color)
{
    QueueMesh(circle_, x, y, rx, ry, color);
}

bool Renderer::IsInitialized() const
{
    return stream_ && batchProgram_ && font_ && font_->Ready();
}

float Renderer::TextWidth(const std::string& text, bool large)
{
    return font_->Width(text, large);
}

std::vector<std::string> Renderer::WrapText(const std::string& text, float width, bool large)
{
    return font_->Wrap(text, width, large);
}

std::string Renderer::FitText(const std::string& text, float width, bool large)
{
    return font_->Fit(text, width, large);
}

void Renderer::Text(float x, float y, const std::string& text, Color color, bool large)
{
    Flush("text");
    FlushArt();
    if (drawingScene_)
    {
        color.r = std::pow(std::max(0.f, color.r), 2.2f);
        color.g = std::pow(std::max(0.f, color.g), 2.2f);
        color.b = std::pow(std::max(0.f, color.b), 2.2f);
    }
    const auto stats = font_->Draw(x, y, text, color, large);
    frameDrawCalls_ += stats.calls;
    counters_.textDraws += stats.calls;
    counters_.upload += stats.bytes;
    glUseProgram(drawingScene_ ? sceneProgram_ : 0);
}

void Renderer::DrawSolidRect(float x, float y, float, float s, float r, float g, float b, float a)
{
    Rect(width_ * .5f + x - s * .5f, height_ * .5f - y - s * .5f, s, s, Color(r, g, b, a));
}

void Renderer::QueueTriangle(Point a, Point b, Point c, Color color)
{
    if (instances_.size() == BatchCapacity)
        Flush("capacity");
    if (drawingScene_)
    {
        color.r = std::pow(std::max(0.f, color.r), 2.2f);
        color.g = std::pow(std::max(0.f, color.g), 2.2f);
        color.b = std::pow(std::max(0.f, color.b), 2.2f);
    }
    instances_.push_back(
        {a, {b.x - a.x, b.y - a.y}, {c.x - a.x, c.y - a.y}, color.r, color.g, color.b, color.a});
    ++counters_.triangles;
}

void Renderer::QueueMesh(const Mesh& mesh, float x, float y, float sx, float sy, Color color)
{
    ++counters_.shapes;
    auto point = [&](size_t i) -> Point
    {
        return {x + mesh.vertices[i].x * sx, y + mesh.vertices[i].y * sy};
    };
    for (size_t i = 1; i + 1 < mesh.vertices.size(); ++i)
        QueueTriangle(point(0), point(i), point(i + 1), color);
}

void Renderer::Flush(const char* reason)
{
    if (instances_.empty())
        return;
    if (std::strcmp(reason, "text") == 0)
        ++counters_.text;
    else if (std::strcmp(reason, "capacity") == 0)
        ++counters_.capacity;
    else if (std::strcmp(reason, "asset") == 0)
        ++counters_.artFlush;
    else if (std::strcmp(reason, "scene") == 0)
        ++counters_.scene;
    else
        ++counters_.end;
    if (instancing_)
    {
        glUseProgram(instanceProgram_);
        glBindBuffer(GL_ARRAY_BUFFER, triangle_.buffer);
        glEnableVertexAttribArray(attributes_[0]);
        glVertexAttribPointer(attributes_[0], 2, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), nullptr);
        glBindBuffer(GL_ARRAY_BUFFER, stream_);
        const size_t bytes = instances_.size() * sizeof(Instance);
        glBufferData(GL_ARRAY_BUFFER, bytes, instances_.data(), GL_STREAM_DRAW);
        counters_.upload += bytes;
        const size_t offsets[] = {offsetof(Instance, origin),
                                  offsetof(Instance, edge1),
                                  offsetof(Instance, edge2),
                                  offsetof(Instance, r)};
        for (int i = 1; i < 5; ++i)
        {
            glEnableVertexAttribArray(attributes_[i]);
            glVertexAttribPointer(attributes_[i],
                                  i == 4 ? 4 : 2,
                                  GL_FLOAT,
                                  GL_FALSE,
                                  sizeof(Instance),
                                  reinterpret_cast<const void*>(offsets[i - 1]));
            if (GLEW_VERSION_3_3)
                glVertexAttribDivisor(attributes_[i], 1);
            else
                glVertexAttribDivisorARB(attributes_[i], 1);
        }
        if (GLEW_VERSION_3_3)
            glDrawArraysInstanced(GL_TRIANGLES, 0, 3, static_cast<GLsizei>(instances_.size()));
        else
            glDrawArraysInstancedARB(GL_TRIANGLES, 0, 3, static_cast<GLsizei>(instances_.size()));
        for (int i = 1; i < 5; ++i)
        {
            if (GLEW_VERSION_3_3)
                glVertexAttribDivisor(attributes_[i], 0);
            else
                glVertexAttribDivisorARB(attributes_[i], 0);
        }
        for (int i = 0; i < 5; ++i)
            glDisableVertexAttribArray(attributes_[i]);
    }
    else
    {
        // OpenGL 2.0 compatibility fallback: same order and colors, one streamed draw.
        glUseProgram(batchProgram_);
        expanded_.clear();
        for (const auto& instance : instances_)
        {
            for (Point p :
                 {instance.origin,
                  Point{instance.origin.x + instance.edge1.x, instance.origin.y + instance.edge1.y},
                  Point{instance.origin.x + instance.edge2.x,
                        instance.origin.y + instance.edge2.y}})
                expanded_.push_back({p, instance.r, instance.g, instance.b, instance.a});
        }
        glBindBuffer(GL_ARRAY_BUFFER, stream_);
        const size_t bytes = expanded_.size() * sizeof(BatchVertex);
        glBufferData(GL_ARRAY_BUFFER, bytes, expanded_.data(), GL_STREAM_DRAW);
        counters_.upload += bytes;
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        glVertexPointer(2, GL_FLOAT, sizeof(BatchVertex), nullptr);
        glColorPointer(4,
                       GL_FLOAT,
                       sizeof(BatchVertex),
                       reinterpret_cast<const void*>(offsetof(BatchVertex, r)));
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(expanded_.size()));
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
    ++frameDrawCalls_;
    ++counters_.batches;
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(drawingScene_ ? sceneProgram_ : 0);
    instances_.clear();
}

void Renderer::EndFrame()
{
    Flush("end");
    FlushArt();
}

void Renderer::InitializeDiagnostics()
{
    logStart_ = std::chrono::steady_clock::now();
    lastLogFlush_ = logStart_;
    wchar_t local[32768] = {};
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 32768);
    if (!length || length >= 32768)
    {
        std::cerr << "[Renderer] LOCALAPPDATA unavailable; disk cache and logs disabled.\n";
        return;
    }
    dataDirectory_ = std::wstring(local) + L"\\2026GSE01";
    CreateDirectoryW(dataDirectory_.c_str(), nullptr);
    CreateDirectoryW((dataDirectory_ + L"\\MeshCache").c_str(), nullptr);
    CreateDirectoryW((dataDirectory_ + L"\\Performance").c_str(), nullptr);
    SYSTEMTIME time;
    GetLocalTime(&time);
    std::wostringstream session;
    session << dataDirectory_ << L"\\Performance\\" << time.wYear << L'-' << time.wMonth << L'-'
            << time.wDay << L'_' << time.wHour << L'-' << time.wMinute << L'-' << time.wSecond
            << L'_' << GetCurrentProcessId();
    events_.open((session.str() + L".log").c_str());
    framesLog_.open((session.str() + L".csv").c_str());
    if (!events_ || !framesLog_)
        std::cerr << "[Renderer] Cannot open performance logs.\n";
    std::wcout << L"[Renderer] Analysis logs: " << session.str() << L".{log,csv}\n";
    events_ << "schema=4 renderer=ordered-triangle-and-gltf-skin-v1\nvendor="
            << glGetString(GL_VENDOR) << "\ngpu=" << glGetString(GL_RENDERER)
            << "\ngl=" << glGetString(GL_VERSION)
            << "\nBuffer strategy: 4 immutable primitives + 2 reusable streams; no per-frame mesh "
               "creation.\n";
    framesLog_ << "frame,elapsed_s,width,height,hdr,instancing,draw_calls,batch_calls,post_calls,"
                  "shape_requests,triangle_instances,upload_bytes,flush_text,flush_capacity,flush_"
                  "scene,flush_end,draw_cpu_ms,swap_cpu_ms,exposure,bloom,vignette,edge_blur,mesh_"
                  "creates,text_draw_calls,art_draw_calls,art_triangles,flush_art,event_cpu_ms,"
                  "update_cpu_ms,frame_wait_ms,loop_wall_ms\n";
}

Renderer::Mesh Renderer::LoadPrimitive(const wchar_t* name, const std::vector<MeshVertex>& expected)
{
    // Fixed-size, versioned cache: validate against canonical data before using any bytes.
    std::vector<MeshVertex> vertices(expected.size());
    const std::wstring path = dataDirectory_ + L"\\MeshCache\\" + name;
    const std::uint32_t magic = 0x3148534d, count = static_cast<std::uint32_t>(expected.size());
    bool hit = false;
    if (!dataDirectory_.empty())
    {
        std::ifstream input(path.c_str(), std::ios::binary);
        std::uint32_t storedMagic = 0, storedCount = 0;
        input.read(reinterpret_cast<char*>(&storedMagic), sizeof(storedMagic));
        input.read(reinterpret_cast<char*>(&storedCount), sizeof(storedCount));
        if (input && storedMagic == magic && storedCount == count)
        {
            input.read(reinterpret_cast<char*>(vertices.data()),
                       vertices.size() * sizeof(MeshVertex));
            hit = input && input.peek() == std::char_traits<char>::eof() &&
                  std::memcmp(
                      vertices.data(), expected.data(), vertices.size() * sizeof(MeshVertex)) == 0;
        }
    }
    if (!hit)
    {
        vertices = expected;
        if (!dataDirectory_.empty())
        {
            const std::wstring temporary =
                path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
            std::ofstream output(temporary.c_str(), std::ios::binary | std::ios::trunc);
            output.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
            output.write(reinterpret_cast<const char*>(&count), sizeof(count));
            output.write(reinterpret_cast<const char*>(vertices.data()),
                         vertices.size() * sizeof(MeshVertex));
            output.close();
            if (!output || !MoveFileExW(temporary.c_str(),
                                        path.c_str(),
                                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                events_ << "cache_write_failed win32=" << GetLastError() << '\n';
                std::cerr << "[MeshCache] Write failed; using memory geometry.\n";
                DeleteFileW(temporary.c_str());
            }
        }
    }
    std::wstring wideName(name);
    events_ << "mesh=" << std::string(wideName.begin(), wideName.end())
            << " cache=" << (hit ? "disk-hit" : "rebuild") << " vertices=" << count
            << " bytes=" << count * sizeof(MeshVertex) << '\n';
    return CreateMesh(vertices);
}

void Renderer::LogFrame(double drawMs, double swapMs, double eventMs, double updateMs,
                        double waitMs, double loopMs)
{
    ++frameIndex_;
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - logStart_).count();
    framesLog_ << std::fixed << std::setprecision(4) << frameIndex_ << ',' << elapsed << ','
               << width_ << ',' << height_ << ',' << (ready_ && effects_.enabled) << ','
               << instancing_ << ',' << frameDrawCalls_ << ',' << counters_.batches << ','
               << counters_.post << ',' << counters_.shapes << ',' << counters_.triangles << ','
               << counters_.upload << ',' << counters_.text << ',' << counters_.capacity << ','
               << counters_.scene << ',' << counters_.end << ',' << drawMs << ',' << swapMs << ','
               << effects_.exposure << ',' << effects_.bloomStrength << ','
               << effects_.vignetteStrength << ',' << effects_.edgeBlurStrength << ','
               << meshCreates_ << ',' << counters_.textDraws << ',' << counters_.artDraws << ','
               << counters_.artTriangles << ',' << counters_.artFlush << ',' << eventMs << ','
               << updateMs << ',' << waitMs << ',' << loopMs << '\n';
    if (now - lastLogFlush_ >= std::chrono::seconds(1))
    {
        lastLogFlush_ = now;
        framesLog_.flush();
        events_.flush();
        std::cout << "[Batch] shapes=" << counters_.shapes << " triangles=" << counters_.triangles
                  << " batches=" << counters_.batches << " post=" << counters_.post
                  << " art_draws=" << counters_.artDraws
                  << " art_triangles=" << counters_.artTriangles
                  << " flush_art=" << counters_.artFlush << " text=" << counters_.textDraws
                  << " upload_bytes=" << counters_.upload
                  << " flush(text/capacity/scene/end)=" << counters_.text << '/'
                  << counters_.capacity << '/' << counters_.scene << '/' << counters_.end << '\n';
    }
}

void Renderer::LogSummary(const std::string& summary)
{
    events_ << summary;
    if (!framesLog_ || !events_)
    {
        // Report once, without flooding the console after a disk failure.
        static bool reported = false;
        if (!reported)
        {
            std::cerr << "[Perf] File logging unavailable; console logging remains active.\n";
            reported = true;
        }
    }
}

bool Renderer::DrawArt(const art::Request& request)
{
    if (!art_ || !art_->Ready())
        return false;
    Flush("asset");
    return art_->Submit(request);
}

void Renderer::FlushArt()
{
    if (!art_)
        return;
    const auto stats = art_->Flush(width_, height_, drawingScene_);
    frameDrawCalls_ += stats.calls;
    counters_.artDraws += stats.calls;
    counters_.artTriangles += stats.triangles;
    counters_.upload += stats.bytes;
    meshCreates_ += stats.created;
    glUseProgram(drawingScene_ ? sceneProgram_ : 0);
}
