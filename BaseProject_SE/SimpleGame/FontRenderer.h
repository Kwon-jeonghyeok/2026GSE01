#pragma once
#include <memory>
#include <string>
#include <vector>
#include <cstdint>
#include "Dependencies/glew.h"
struct Color;

class FontRenderer
{
public:
    explicit FontRenderer(GLuint program);
    ~FontRenderer();
    bool Ready() const;

    struct Stats
    {
        std::uint64_t calls = 0, bytes = 0;
    };

    Stats Draw(float x, float baseline, const std::string& utf8, Color color, bool large);
    float Width(const std::string& utf8, bool large);
    std::vector<std::string> Wrap(const std::string& utf8, float width, bool large);
    std::string Fit(const std::string& utf8, float width, bool large);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
