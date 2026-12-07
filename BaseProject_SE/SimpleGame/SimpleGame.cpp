/*
Copyright 2022 Lee Taek Hee (Tech University of Korea)
This program is free software: you can redistribute it and/or modify
it under the terms of the What The Hell License. Do it plz.
This program is distributed WITHOUT ANY WARRANTY.
*/
#include "stdafx.h"
#include "Renderer.h"
#include "Game.h"
#include "MonitoringServer.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <memory>
#include <chrono>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <limits>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cmath>

namespace
{
    std::unique_ptr<Renderer> renderer;
    std::unique_ptr<ash::Game> game;
    ash::MonitoringServer monitor;
    std::uint64_t monitorSequence = 0;
    auto monitorUpdated = std::chrono::steady_clock::now();
    auto previous = std::chrono::steady_clock::now();
    using Clock = std::chrono::steady_clock;
    GLFWwindow* window = nullptr;
    int framebufferWidth = 1280, framebufferHeight = 800;
    bool resizePending = false;

    struct LoopSettings
    {
        int swapInterval = 0;
        double fpsLimit = 0;
    };

    double Milliseconds(Clock::time_point begin, Clock::time_point end)
    {
        return std::chrono::duration<double, std::milli>(end - begin).count();
    }

    class FrameProfiler
    {
    public:
        double FPS = 0, FrameMs = 0;

        void BeginFrame()
        {
            if (!started_)
            {
                windowStart_ = std::chrono::steady_clock::now();
                started_ = true;
            }
        }

        void EndFrame(std::uint64_t drawCalls, double events, double update,
                      double draw, double swap, double wait)
        {
            ++frames_;
            eventMs_ += events;
            updateMs_ += update;
            drawMs_ += draw;
            swapMs_ += swap;
            waitMs_ += wait;
            totalDrawCalls_ += drawCalls;
            minDrawCalls_ = std::min(minDrawCalls_, drawCalls);
            maxDrawCalls_ = std::max(maxDrawCalls_, drawCalls);
            const auto now = std::chrono::steady_clock::now();
            const double seconds = std::chrono::duration<double>(now - windowStart_).count();
            if (seconds < 1.0)
                return;

            FPS = frames_ / seconds;
            FrameMs = seconds * 1000.0 / frames_;
            std::ostringstream log;
            log << std::fixed << std::setprecision(1) << "[Perf] FPS=" << frames_ / seconds
                << " | frame_ms(avg)=" << seconds * 1000.0 / frames_
                << " | DrawCalls/frame last=" << drawCalls
                << " avg=" << double(totalDrawCalls_) / frames_ << " min=" << minDrawCalls_
                << " max=" << maxDrawCalls_
                << " | stage_ms(avg) event=" << eventMs_ / frames_
                << " update=" << updateMs_ / frames_ << " draw=" << drawMs_ / frames_
                << " swap=" << swapMs_ / frames_ << " wait=" << waitMs_ / frames_ << '\n';
            std::cout << log.str();
            if (renderer)
                renderer->LogSummary(log.str());

            windowStart_ = now;
            frames_ = totalDrawCalls_ = maxDrawCalls_ = 0;
            minDrawCalls_ = (std::numeric_limits<std::uint64_t>::max)();
            eventMs_ = updateMs_ = drawMs_ = swapMs_ = waitMs_ = 0;
        }

    private:
        bool started_ = false;
        std::chrono::steady_clock::time_point windowStart_;
        std::uint64_t frames_ = 0, totalDrawCalls_ = 0, maxDrawCalls_ = 0;
        std::uint64_t minDrawCalls_ = (std::numeric_limits<std::uint64_t>::max)();
        double eventMs_ = 0, updateMs_ = 0, drawMs_ = 0, swapMs_ = 0, waitMs_ = 0;
    };

    FrameProfiler profiler;

    void PublishMonitoring()
    {
        if (!game || !monitor.Running())
            return;
        const auto start = std::chrono::steady_clock::now();
        try
        {
            auto json = game->MonitoringJSON(++monitorSequence,
                                             profiler.FPS,
                                             profiler.FrameMs,
                                             renderer ? renderer->FrameDrawCalls() : 0);
            const auto bytes = json.size();
            monitor.Publish(std::move(json));
            if (monitorSequence == 1 || monitorSequence % 10 == 0)
                std::cout << "[Monitor] sequence=" << monitorSequence << " bytes=" << bytes
                          << " snapshot_ms="
                          << std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - start)
                                 .count()
                          << '\n';
        }
        catch (const std::exception& error)
        {
            std::cerr << "[Monitor] Snapshot failed: " << error.what() << '\n';
        }
    }

    void Resize(GLFWwindow*, int w, int h)
    {
        // Defer FBO allocation until after event polling, coalescing resize events.
        framebufferWidth = w;
        framebufferHeight = h;
        resizePending = true;
    }

    void Tick(Clock::time_point now)
    {
        double dt = std::chrono::duration<double>(now - previous).count();
        previous = now;
        if (dt > .05)
            dt = .05;
        if (game)
            game->Update(dt);
        if (now - monitorUpdated >= std::chrono::seconds(1))
        {
            monitorUpdated = now;
            PublishMonitoring();
        }
    }

    void Down(unsigned char k)
    {
        if (renderer && (k == '[' || k == ']'))
        {
            float& exposure = renderer->Effects().exposure;
            exposure += (k == '[' ? -.1f : .1f);
            if (exposure < .1f)
                exposure = .1f;
            if (exposure > 5.f)
                exposure = 5.f;
            return;
        }
        if (game)
            game->KeyDown(k);
    }

    void MouseButton(GLFWwindow* handle, int button, int action, int)
    {
        if (!game || !game->SettingsOpen() || button != GLFW_MOUSE_BUTTON_LEFT || action != GLFW_PRESS)
            return;
        int width, height;
        double x, y;
        glfwGetWindowSize(handle, &width, &height);
        glfwGetCursorPos(handle, &x, &y);
        if (width <= 0 || height <= 0)
            return;
        bool quit = false;
        game->ClickSettings(float(x * framebufferWidth / width), float(y * framebufferHeight / height),
                            framebufferWidth, framebufferHeight, quit);
        if (quit)
            glfwSetWindowShouldClose(handle, GLFW_TRUE);
    }

    void Special(int key)
    {
        if (!renderer)
            return;
        auto& e = renderer->Effects();
        switch (key)
        {
        case GLFW_KEY_F1:
            e.enabled = !e.enabled;
            break;
        case GLFW_KEY_F2:
            e.bloomStrength = e.bloomStrength > 0 ? 0.f : .32f;
            break;
        case GLFW_KEY_F3:
            e.vignetteStrength = e.vignetteStrength > 0 ? 0.f : .38f;
            break;
        case GLFW_KEY_F4:
            e.edgeBlurStrength = e.edgeBlurStrength > 0 ? 0.f : .65f;
            break;
        case GLFW_KEY_F5:
            e = PostProcessSettings{};
            break;
        }
    }

    int GameKey(int key)
    {
        // Physical keys keep WASD working with Korean IME and changing Shift/Caps Lock.
        if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z)
            return 'a' + key - GLFW_KEY_A;
        if ((key >= GLFW_KEY_0 && key <= GLFW_KEY_9) || key == GLFW_KEY_SPACE ||
            key == GLFW_KEY_COMMA || key == GLFW_KEY_PERIOD || key == GLFW_KEY_MINUS ||
            key == GLFW_KEY_EQUAL || key == GLFW_KEY_LEFT_BRACKET ||
            key == GLFW_KEY_RIGHT_BRACKET)
            return key;
        if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9)
            return '0' + key - GLFW_KEY_KP_0;
        switch (key)
        {
        case GLFW_KEY_ESCAPE:
            return 27;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER:
            return 13;
        case GLFW_KEY_TAB:
            return 9;
        case GLFW_KEY_BACKSPACE:
            return 8;
        case GLFW_KEY_KP_ADD:
            return '+';
        case GLFW_KEY_KP_SUBTRACT:
            return '-';
        default:
            return -1;
        }
    }

    void Key(GLFWwindow*, int key, int, int action, int)
    {
        if (action == GLFW_REPEAT)
            return;
        if (action == GLFW_PRESS && key >= GLFW_KEY_F1 && key <= GLFW_KEY_F5)
        {
            Special(key);
            return;
        }
        const int translated = GameKey(key);
        if (translated < 0)
            return;
        if (action == GLFW_PRESS)
            Down(static_cast<unsigned char>(translated));
        else if (action == GLFW_RELEASE && game)
            game->KeyUp(static_cast<unsigned char>(translated));
    }

    void Focus(GLFWwindow*, int focused)
    {
        if (!focused && game)
            game->ClearInput();
    }

    void CursorEnter(GLFWwindow*, int entered)
    {
        if (!entered && game)
            game->ClearInput();
    }

    void Iconify(GLFWwindow*, int iconified)
    {
        if (iconified && game)
            game->ClearInput();
    }

    void Error(int code, const char* description)
    {
        std::cerr << "[GLFW] code=" << code << " " << description << '\n';
    }

    bool ParseSettings(int argc, char** argv, LoopSettings& settings)
    {
        for (int i = 1; i < argc; ++i)
        {
            if (std::strcmp(argv[i], "--vsync=0") == 0)
                settings.swapInterval = 0;
            else if (std::strcmp(argv[i], "--vsync=1") == 0)
                settings.swapInterval = 1;
            else if (std::strncmp(argv[i], "--fps=", 6) == 0)
            {
                char* end = nullptr;
                const double value = std::strtod(argv[i] + 6, &end);
                if (end == argv[i] + 6 || *end || !std::isfinite(value) ||
                    value < 0 || (value > 0 && value < 1) || value > 1000)
                    return false;
                settings.fpsLimit = value;
            }
            else
                return false;
        }
        return true;
    }

    void Run(const LoopSettings& settings)
    {
        previous = Clock::now();
        monitorUpdated = previous;
        auto nextFrame = previous;
        const auto interval = settings.fpsLimit > 0
            ? std::chrono::duration_cast<Clock::duration>(
                  std::chrono::duration<double>(1.0 / settings.fpsLimit))
            : Clock::duration::zero();
        while (!glfwWindowShouldClose(window))
        {
            const auto loopStart = Clock::now();
            glfwPollEvents();
            const auto eventEnd = Clock::now();
            // The optional limiter sleeps while still servicing input; never busy-spins.
            while (interval != Clock::duration::zero() && !glfwWindowShouldClose(window) &&
                   !glfwGetWindowAttrib(window, GLFW_ICONIFIED))
            {
                const auto now = Clock::now();
                if (now >= nextFrame)
                    break;
                glfwWaitEventsTimeout(std::chrono::duration<double>(nextFrame - now).count());
            }
            if (glfwWindowShouldClose(window))
                break;
            if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) ||
                framebufferWidth <= 0 || framebufferHeight <= 0)
            {
                glfwWaitEventsTimeout(.1);
                previous = nextFrame = Clock::now();
                profiler = FrameProfiler{};
                if (previous - monitorUpdated >= std::chrono::seconds(1))
                {
                    monitorUpdated = previous;
                    PublishMonitoring();
                }
                continue;
            }
            const auto updateStart = Clock::now();
            nextFrame = updateStart + interval;
            profiler.BeginFrame();
            if (resizePending)
            {
                renderer->Resize(framebufferWidth, framebufferHeight);
                resizePending = false;
            }
            Tick(updateStart);
            const auto drawStart = Clock::now();
            game->Draw(*renderer);
            renderer->EndFrame();
            const auto swapStart = Clock::now();
            glfwSwapBuffers(window);
            const auto swapEnd = Clock::now();
            const double eventMs = Milliseconds(loopStart, eventEnd);
            const double waitMs = Milliseconds(eventEnd, updateStart);
            const double updateMs = Milliseconds(updateStart, drawStart);
            const double drawMs = Milliseconds(drawStart, swapStart);
            const double swapMs = Milliseconds(swapStart, swapEnd);
            renderer->LogFrame(drawMs, swapMs, eventMs, updateMs, waitMs,
                               Milliseconds(loopStart, swapEnd));
            profiler.EndFrame(renderer->FrameDrawCalls(), eventMs, updateMs, drawMs, swapMs, waitMs);
        }
    }

    void Shutdown()
    {
        monitor.Stop();
        if (game)
            game->Save();
        game.reset();
        renderer.reset();
        if (window)
        {
            glfwDestroyWindow(window);
            window = nullptr;
        }
        glfwTerminate();
    }
} // namespace

int main(int argc, char** argv)
{
    LoopSettings settings;
    if (!ParseSettings(argc, argv, settings))
    {
        std::cerr << "사용법: SimpleGame.exe [--vsync=0|1] [--fps=0 또는 1~1000]\n";
        return 1;
    }
    glfwSetErrorCallback(Error);
    if (!glfwInit())
        return 1;
    // The renderer uses GLSL 1.20 and compatibility APIs. Do not request a core profile.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);
    glfwWindowHint(GLFW_ALPHA_BITS, 8);
    glfwWindowHint(GLFW_SAMPLES, 0);
    glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_FALSE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_FALSE);
    window = glfwCreateWindow(1280, 800, "재와 잔광 · 2026GSE01", nullptr, nullptr);
    if (!window)
    {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(settings.swapInterval);
    glfwSetWindowSizeLimits(window, 960, 640, GLFW_DONT_CARE, GLFW_DONT_CARE);
    if (glewInit() != GLEW_OK || !GLEW_VERSION_2_0)
    {
        std::cerr << "OpenGL 2.0 compatibility support is required.\n";
        Shutdown();
        return 1;
    }
    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    renderer.reset(new Renderer(framebufferWidth, framebufferHeight));
    if (!renderer->IsInitialized())
    {
        std::cerr << "렌더러 또는 한글 글꼴을 초기화하지 못했습니다. 셰이더 배포와 그래픽 지원을 "
                     "확인해 주세요.\n";
        Shutdown();
        return 1;
    }
    game.reset(new ash::Game());
    monitor.Start();
    PublishMonitoring();
    glfwSetFramebufferSizeCallback(window, Resize);
    glfwSetKeyCallback(window, Key);
    glfwSetMouseButtonCallback(window, MouseButton);
    glfwSetWindowFocusCallback(window, Focus);
    glfwSetCursorEnterCallback(window, CursorEnter);
    glfwSetWindowIconifyCallback(window, Iconify);
    GLint depthBits = 0;
    glGetIntegerv(GL_DEPTH_BITS, &depthBits);
    std::ostringstream configuration;
    configuration << "[Window] backend=GLFW version=" << glfwGetVersionString()
                  << " vsync=" << settings.swapInterval << " fps_limit=" << settings.fpsLimit
                  << " framebuffer=" << framebufferWidth << 'x' << framebufferHeight
                  << " depth_bits=" << depthBits
                  << " context=" << glfwGetWindowAttrib(window, GLFW_CONTEXT_VERSION_MAJOR)
                  << '.' << glfwGetWindowAttrib(window, GLFW_CONTEXT_VERSION_MINOR) << '\n';
    std::cout << configuration.str();
    renderer->LogSummary(configuration.str());
    Run(settings);
    Shutdown();
    return 0;
}
