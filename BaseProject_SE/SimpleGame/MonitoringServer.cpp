#include "stdafx.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include "MonitoringServer.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <thread>

#pragma comment(lib, "Ws2_32.lib")

namespace ash
{
    struct MonitoringServer::Impl
    {
        SOCKET listener = INVALID_SOCKET;
        bool winsock = false;
        std::atomic<bool> running{false};
        std::thread worker;
        std::mutex mutex;
        std::shared_ptr<const std::string> state;
        std::string html;

        void Reply(SOCKET client, const char* status, const char* type, const std::string& body)
        {
            const std::string headers = std::string("HTTP/1.1 ") + status +
                                        "\r\nContent-Type: " + type +
                                        "\r\nContent-Length: " + std::to_string(body.size()) +
                                        "\r\nCache-Control: no-store\r\nConnection: "
                                        "close\r\nX-Content-Type-Options: nosniff"
                                        "\r\nContent-Security-Policy: default-src 'self'; "
                                        "script-src 'self' 'unsafe-inline'; "
                                        "style-src 'self' 'unsafe-inline'; connect-src 'self'; "
                                        "frame-ancestors 'none'\r\n\r\n";
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            for (const auto* part : {&headers, &body})
            {
                size_t offset = 0;
                while (running && offset < part->size() &&
                       std::chrono::steady_clock::now() < deadline)
                {
                    const int length = int(std::min<size_t>(65536, part->size() - offset));
                    const int sent = send(client, part->data() + offset, length, 0);
                    if (sent <= 0)
                        return;
                    offset += size_t(sent);
                }
                if (offset != part->size())
                    return;
            }
        }

        void Handle(SOCKET client)
        {
            DWORD timeout = 250;
            setsockopt(client,
                       SOL_SOCKET,
                       SO_RCVTIMEO,
                       reinterpret_cast<const char*>(&timeout),
                       sizeof(timeout));
            setsockopt(client,
                       SOL_SOCKET,
                       SO_SNDTIMEO,
                       reinterpret_cast<const char*>(&timeout),
                       sizeof(timeout));
            // The accepted socket may inherit the nonblocking listener setting.
            u_long blocking = 0;
            ioctlsocket(client, FIONBIO, &blocking);
            std::string request;
            char buffer[2048];
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
            while (running && request.find("\r\n\r\n") == std::string::npos)
            {
                if (request.size() >= 8192 || std::chrono::steady_clock::now() >= deadline)
                    return;
                const int count = recv(client, buffer, sizeof(buffer), 0);
                if (count <= 0)
                    return;
                request.append(buffer, size_t(count));
            }
            std::istringstream lines(request);
            std::string first, line, host;
            std::getline(lines, first);
            while (std::getline(lines, line) && line != "\r")
            {
                const auto colon = line.find(':');
                if (colon == std::string::npos)
                    continue;
                std::string name = line.substr(0, colon);
                for (auto& c : name)
                    if (c >= 'A' && c <= 'Z')
                        c += 'a' - 'A';
                if (name == "host")
                {
                    host = line.substr(colon + 1);
                    const auto start = host.find_first_not_of(" \t");
                    host = start == std::string::npos ? "" : host.substr(start);
                    host.erase(host.find_last_not_of(" \t\r") + 1);
                }
            }
            if (host != "127.0.0.1:8765" && host != "localhost:8765")
            {
                Reply(client, "403 Forbidden", "text/plain; charset=utf-8", "Local host required.");
                return;
            }
            std::istringstream start(first);
            std::string method, path, version;
            start >> method >> path >> version;
            if (method != "GET")
                Reply(client, "405 Method Not Allowed", "text/plain; charset=utf-8", "GET only.");
            else if (path == "/" || path == "/index.html")
                Reply(client, "200 OK", "text/html; charset=utf-8", html);
            else if (path == "/api/state")
            {
                std::shared_ptr<const std::string> snapshot;
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    snapshot = state;
                }
                if (snapshot)
                    Reply(client, "200 OK", "application/json; charset=utf-8", *snapshot);
                else
                    Reply(client,
                          "503 Service Unavailable",
                          "application/json; charset=utf-8",
                          "{\"status\":\"starting\"}");
            }
            else
                Reply(client, "404 Not Found", "text/plain; charset=utf-8", "Not found.");
        }

        void Run()
        {
            while (running)
            {
                fd_set readers;
                FD_ZERO(&readers);
                FD_SET(listener, &readers);
                timeval timeout{0, 200000};
                const int ready = select(0, &readers, nullptr, nullptr, &timeout);
                if (ready == SOCKET_ERROR)
                {
                    std::cerr << "[Monitor] select failed: " << WSAGetLastError() << '\n';
                    running = false;
                    break;
                }
                if (ready == 0 || !running)
                    continue;
                const SOCKET client = accept(listener, nullptr, nullptr);
                if (client == INVALID_SOCKET)
                    continue;
                try
                {
                    Handle(client);
                }
                catch (const std::exception& error)
                {
                    std::cerr << "[Monitor] Request failed: " << error.what() << '\n';
                }
                closesocket(client);
            }
        }
    };

    MonitoringServer::MonitoringServer() : impl_(new Impl)
    {
    }

    MonitoringServer::~MonitoringServer()
    {
        Stop();
    }

    bool MonitoringServer::Running() const
    {
        return impl_->running.load();
    }

    bool MonitoringServer::Start()
    {
        if (Running())
            return true;
        Stop();
        wchar_t executable[32768] = {};
        const DWORD count = GetModuleFileNameW(nullptr, executable, 32768);
        if (!count || count >= 32768)
            return false;
        const std::wstring path(executable, count);
        const auto htmlPath = path.substr(0, path.find_last_of(L"\\/")) + L"\\Monitor\\index.html";
        std::ifstream file(htmlPath.c_str(), std::ios::binary);
        if (!file)
        {
            std::cerr << "[Monitor] Missing Monitor/index.html beside the executable. Rebuild to "
                         "copy assets.\n";
            return false;
        }
        impl_->html.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        WSADATA data{};
        const int startup = WSAStartup(MAKEWORD(2, 2), &data);
        if (startup != 0)
        {
            std::cerr << "[Monitor] WSAStartup failed: " << startup << '\n';
            return false;
        }
        impl_->winsock = true;
        impl_->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (impl_->listener == INVALID_SOCKET)
        {
            std::cerr << "[Monitor] socket failed: " << WSAGetLastError() << '\n';
            Stop();
            return false;
        }
        const BOOL exclusive = TRUE;
        setsockopt(impl_->listener,
                   SOL_SOCKET,
                   SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char*>(&exclusive),
                   sizeof(exclusive));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(8765);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(impl_->listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) ==
                SOCKET_ERROR ||
            listen(impl_->listener, 8) == SOCKET_ERROR)
        {
            std::cerr << "[Monitor] Cannot listen on 127.0.0.1:8765 (port may be occupied): "
                      << WSAGetLastError() << '\n';
            Stop();
            return false;
        }
        u_long nonblocking = 1;
        if (ioctlsocket(impl_->listener, FIONBIO, &nonblocking) == SOCKET_ERROR)
        {
            Stop();
            return false;
        }
        impl_->running = true;
        try
        {
            impl_->worker = std::thread(
                [this]()
                {
                    impl_->Run();
                });
        }
        catch (const std::exception& error)
        {
            std::cerr << "[Monitor] Worker failed: " << error.what() << '\n';
            Stop();
            return false;
        }
        std::cout << "[Monitor] http://127.0.0.1:8765 | JSON: /api/state | refresh=1s\n";
        return true;
    }

    void MonitoringServer::Stop()
    {
        impl_->running = false;
        if (impl_->worker.joinable())
            impl_->worker.join();
        if (impl_->listener != INVALID_SOCKET)
        {
            closesocket(impl_->listener);
            impl_->listener = INVALID_SOCKET;
        }
        if (impl_->winsock)
        {
            WSACleanup();
            impl_->winsock = false;
        }
    }

    void MonitoringServer::Publish(std::string json)
    {
        auto snapshot = std::make_shared<const std::string>(std::move(json));
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->state = std::move(snapshot);
    }
} // namespace ash
