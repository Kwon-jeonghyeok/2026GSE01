#pragma once
#include <string>
#include <vector>
#include <map>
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

    bool IsInitialized() const
    {
        return true;
    }

    void Resize(int width, int height);
    void Begin();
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

    void Polygon(const std::vector<Point>& points, Color color);
    void Rect(float x, float y, float w, float h, Color color);
    void Ellipse(float x, float y, float rx, float ry, Color color);
    void Text(float x, float y, const std::string& text, Color color, bool large = false);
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
    std::uint64_t frameDrawCalls_ = 0;

    struct MeshVertex
    {
        float x, y, u, v;
    };

    struct Mesh
    {
        GLuint buffer = 0;
        GLsizei count = 0;
        std::uint64_t lastUsed = 0;
    };

    Mesh rectangle_, circle_, screen_;
    std::map<std::vector<float>, Mesh> polygonCache_;
    std::uint64_t meshClock_ = 0;
    Mesh CreateMesh(const std::vector<MeshVertex>& vertices);
    void DrawMesh(const Mesh& mesh, float x, float y, float sx = 1, float sy = 1);
    void CreatePrimitives();
    void ReleaseMeshes();
    int width_, height_;
    PostProcessSettings effects_;
    bool supported_ = false, ready_ = false, drawingScene_ = false;
    GLuint framebuffers_[5] = {}, textures_[5] = {};
    GLuint sceneProgram_ = 0, filterProgram_ = 0, compositeProgram_ = 0;
    void ReleaseTargets();
    void CreateTargets();
    void SetColor(Color c);
    void ScreenQuad();
    void Filter(GLuint source, int destination, float dx, float dy, int mode);
};
