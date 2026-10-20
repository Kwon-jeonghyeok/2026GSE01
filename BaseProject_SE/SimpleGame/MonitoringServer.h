#pragma once
#include <memory>
#include <string>

namespace ash
{
    // Receives immutable JSON snapshots. The network thread never accesses Game or OpenGL.
    class MonitoringServer
    {
    public:
        MonitoringServer();
        ~MonitoringServer();
        MonitoringServer(const MonitoringServer&) = delete;
        MonitoringServer& operator=(const MonitoringServer&) = delete;
        bool Start();
        void Stop();
        bool Running() const;
        void Publish(std::string json);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
} // namespace ash
