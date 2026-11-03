#pragma once
#include <string>
#include <memory>
class FontRenderer;

namespace art
{
    class ArtLibrary;
    struct Request;
} // namespace art

#include <vector>
#include <fstream>
#include <chrono>
#include <cstdint>
#include "Dependencies/glew.h"

struct Color
{
    float r, g, b, a;

    Color(float R, float G, float B, float A = 1) : r(R), g(G), b(B), a(A)
    {
    }
};

struct Point
{
    float x, y;
};

struct PostProcessSettings
{
    bool enabled = true;
    float exposure = 1.15f;
    float bloomStrength = .32f;
    float bloomThreshold = 1.0f;
    float vignetteStrength = .38f;
    float edgeBlurStrength = .65f;
};

class Renderer
{
public:
    Renderer(int width, int height);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool IsInitialized() const;

    void Resize(int width, int height);
    void Begin();
    void EndFrame();
    void LogFrame(double drawMs, double swapMs, double eventMs, double updateMs,
                  double waitMs, double loopMs);
    void LogSummary(const std::string& summary);
    void EndScene(); // Composite the world before drawing screen-space UI.

    std::uint64_t FrameDrawCalls() const
    {
        return frameDrawCalls_;
    }

    PostProcessSettings& Effects()
    {
        return effects_;
    }

    bool HasHDR() const
    {
        return ready_;
    }

    bool DrawArt(const art::Request& request);
    void FlushArt();
    void Polygon(const std::vector<Point>& points, Color color);
    void Rect(float x, float y, float w, float h, Color color);
    void Ellipse(float x, float y, float rx, float ry, Color color);
    void Text(float x, float y, const std::string& text, Color color, bool large = false);
    float TextWidth(const std::string& text, bool large = false);
    std::vector<std::string> WrapText(const std::string& text, float width, bool large = false);
    std::string FitText(const std::string& text, float width, bool large = false);
    void DrawSolidRect(float x, float y, float z, float size, float r, float g, float b, float a);

    int Width() const
    {
        return width_;
    }

    int Height() const
    {
        return height_;
    }

private:
    std::unique_ptr<FontRenderer> font_;
    std::unique_ptr<art::ArtLibrary> art_;
    GLuint textProgram_ = 0;
    std::uint64_t frameDrawCalls_ = 0;

    struct MeshVertex
    {
        float x, y, u, v;
    };

    struct Mesh
    {
        GLuint buffer = 0;
        GLsizei count = 0;
        std::vector<MeshVertex> vertices;
    };

    Mesh rectangle_, circle_, screen_, triangle_;

    struct Instance
    {
        Point origin, edge1, edge2;
        float r, g, b, a;
    };

    struct BatchVertex
    {
        Point position;
        float r, g, b, a;
    };

    std::vector<Instance> instances_;
    std::vector<BatchVertex> expanded_;
    GLuint stream_ = 0, instanceProgram_ = 0, batchProgram_ = 0;
    GLint attributes_[5] = {};
    bool instancing_ = false;
    static constexpr size_t BatchCapacity = 8192;
    std::wstring dataDirectory_;
    std::ofstream events_, framesLog_;
    std::chrono::steady_clock::time_point logStart_;
    std::chrono::steady_clock::time_point lastLogFlush_;
    std::uint64_t frameIndex_ = 0;
    std::uint64_t meshCreates_ = 0;

    struct Counters
    {
        std::uint64_t artDraws = 0, artTriangles = 0, artFlush = 0;
        std::uint64_t shapes = 0, triangles = 0, batches = 0, post = 0, textDraws = 0;
        std::uint64_t text = 0, capacity = 0, scene = 0, end = 0, upload = 0;
    } counters_;

    void QueueTriangle(Point a, Point b, Point c, Color color);
    void QueueMesh(const Mesh& mesh, float x, float y, float sx, float sy, Color color);
    void Flush(const char* reason);
    void InitializeDiagnostics();
    Mesh LoadPrimitive(const wchar_t* name, const std::vector<MeshVertex>& expected);
    Mesh CreateMesh(const std::vector<MeshVertex>& vertices);
    void DrawMesh(const Mesh& mesh, float x, float y, float sx = 1, float sy = 1);
    void CreatePrimitives();
    void ReleaseMeshes();
    int width_, height_;
    PostProcessSettings effects_;
    bool supported_ = false, ready_ = false, drawingScene_ = false;
    GLuint artDepth_ = 0;
    GLuint framebuffers_[5] = {}, textures_[5] = {};
    GLuint sceneProgram_ = 0, filterProgram_ = 0, compositeProgram_ = 0;
    void ReleaseTargets();
    void CreateTargets();
    void SetColor(Color c);
    void ScreenQuad();
    void Filter(GLuint source, int destination, float dx, float dy, int mode);
};
