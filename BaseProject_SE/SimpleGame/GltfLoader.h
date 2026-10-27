#pragma once
#include "AssetJson.h"
#include "AssetMath.h"
#include <memory>
#include <string>
#include <vector>

namespace art
{
    constexpr size_t MaxJoints = 28;

    struct Vertex
    {
        V3 position, normal;
        float joints[4]{}, weights[4]{1, 0, 0, 0};
        float color[4]{1, 1, 1, 1}, emissive[3]{};
    };

    struct Node
    {
        std::string name;
        int parent = -1, mesh = -1, skin = -1;
        TRS rest;
        M4 matrix;
        bool fixed = false, active = false;
    };

    struct Channel
    {
        int node = -1, width = 3;
        std::string path, interpolation;
        std::vector<float> times, values;
    };

    struct Clip
    {
        std::string name;
        std::vector<Channel> channels;
        float duration = 0;
        bool loop = false;
        float referenceSpeed = 0;
    };

    struct Rig
    {
        std::vector<Node> nodes;
        std::vector<int> joints;
        std::vector<M4> inverseBind;
        std::vector<Clip> clips;
        std::vector<int> order;
        std::vector<TRS> Sample(int clip, double seconds) const;
        std::vector<M4> Palette(const std::vector<TRS>& local) const;
        int FindClip(const std::string& name) const;
        int FindNode(const std::string& name) const;
    };

    static_assert(sizeof(M4) == sizeof(float) * 16, "Bone matrices must be contiguous floats");
    static_assert(sizeof(unsigned) == 4, "GLB indices require 32-bit unsigned");

    struct Model
    {
        std::vector<Vertex> vertices;
        std::vector<unsigned> indices;
        std::shared_ptr<Rig> rig;
    };

    std::shared_ptr<Model> LoadGLB(const std::wstring& path, float femaleFit = -1);
    std::wstring AssetPath(const std::wstring& root, const std::string& relative);
} // namespace art
