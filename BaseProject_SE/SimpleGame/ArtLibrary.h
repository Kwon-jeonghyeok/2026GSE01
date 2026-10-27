#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace art
{
    enum class AssetKind
    {
        Player,
        Citizen,
        Monster,
        Environment,
        Wildlife
    };

    struct Request
    {
        AssetKind kind = AssetKind::Environment;
        std::uint64_t identity = 0, appearance = 0;
        int part = 0, role = 0;
        float screenX = 0, screenY = 0, depth = 0;
        std::int64_t cx = 0, cy = 0;
        double x = 0, y = 0, time = 0;
        float faceX = 0, faceY = 1;
        float attack = -1, hurt = 0, interact = 0;
        float emission = 1;
        float health = -1;
        // Optional explicit imported clip; yaw/root motion is then owned by the clip.
        std::string clip;
    };

    struct DrawStats
    {
        std::uint64_t calls = 0, bytes = 0, triangles = 0, created = 0;
    };

    class ArtLibrary
    {
    public:
        ArtLibrary(unsigned program,
                   bool instancing,
                   std::function<void(const std::string&)> logger);
        ~ArtLibrary();
        ArtLibrary(const ArtLibrary&) = delete;
        ArtLibrary& operator=(const ArtLibrary&) = delete;
        bool Ready() const;
        bool Submit(const Request& request);
        DrawStats Flush(int width, int height, bool hdr);
        void BeginFrame();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
} // namespace art
