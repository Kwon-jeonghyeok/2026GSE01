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
#include <windows.h>
#include "Dependencies/freeglut.h"
#include <memory>
#include <chrono>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <limits>
#include <algorithm>

namespace
{
    std::unique_ptr<Renderer> renderer;
    std::unique_ptr<ash::Game> game;
    ash::MonitoringServer monitor;
    std::uint64_t monitorSequence = 0;
    auto monitorUpdated = std::chrono::steady_clock::now();
    auto previous = std::chrono::steady_clock::now();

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

        void EndFrame(std::uint64_t drawCalls)
        {
            ++frames_;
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
                << " max=" << maxDrawCalls_ << '\n';
            std::cout << log.str();
            if (renderer)
                renderer->LogSummary(log.str());

            windowStart_ = now;
            frames_ = totalDrawCalls_ = maxDrawCalls_ = 0;
            minDrawCalls_ = (std::numeric_limits<std::uint64_t>::max)();
        }

    private:
        bool started_ = false;
        std::chrono::steady_clock::time_point windowStart_;
        std::uint64_t frames_ = 0, totalDrawCalls_ = 0, maxDrawCalls_ = 0;
        std::uint64_t minDrawCalls_ = (std::numeric_limits<std::uint64_t>::max)();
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

    void Display()
    {
        if (game && renderer)
        {
            profiler.BeginFrame();
            const auto drawStart = std::chrono::steady_clock::now();
            game->Draw(*renderer);
            renderer->EndFrame();
            const auto swapStart = std::chrono::steady_clock::now();
            glutSwapBuffers();
            const auto swapEnd = std::chrono::steady_clock::now();
            renderer->LogFrame(
                std::chrono::duration<double, std::milli>(swapStart - drawStart).count(),
                std::chrono::duration<double, std::milli>(swapEnd - swapStart).count());
            profiler.EndFrame(renderer->FrameDrawCalls());
        }
    }

    void Resize(int w, int h)
    {
        if (w < 960 || h < 640)
        {
            glutReshapeWindow(w < 960 ? 960 : w, h < 640 ? 640 : h);
            return;
        }
        if (renderer)
            renderer->Resize(w, h);
    }

    void Tick(int)
    {
        const auto now = std::chrono::steady_clock::now();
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
        glutPostRedisplay();
        glutTimerFunc(16, Tick, 0);
    }

    void Down(unsigned char k, int, int)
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

    void Special(int key, int, int)
    {
        if (!renderer)
            return;
        auto& e = renderer->Effects();
        switch (key)
        {
        case GLUT_KEY_F1:
            e.enabled = !e.enabled;
            break;
        case GLUT_KEY_F2:
            e.bloomStrength = e.bloomStrength > 0 ? 0.f : .32f;
            break;
        case GLUT_KEY_F3:
            e.vignetteStrength = e.vignetteStrength > 0 ? 0.f : .38f;
            break;
        case GLUT_KEY_F4:
            e.edgeBlurStrength = e.edgeBlurStrength > 0 ? 0.f : .65f;
            break;
        case GLUT_KEY_F5:
            e = PostProcessSettings{};
            break;
        }
    }

    void Up(unsigned char k, int, int)
    {
        if (game)
            game->KeyUp(k);
    }

    void Entry(int state)
    {
        if (state == GLUT_LEFT && game)
            game->ClearInput();
    }

    void Visibility(int state)
    {
        if (state != GLUT_VISIBLE && game)
            game->ClearInput();
    }

    void Close()
    {
        monitor.Stop();
        if (game)
            game->Save();
        renderer.reset();
    } // Release GL objects before context destruction.
} // namespace

int main(int argc, char** argv)
{
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGBA | GLUT_DEPTH);
    glutInitWindowSize(1280, 800);
    glutCreateWindow("2026GSE01");
    if (HWND window = WindowFromDC(wglGetCurrentDC()))
        SetWindowTextW(window, L"재와 잔광 · 2026GSE01");
    if (glewInit() != GLEW_OK || !GLEW_VERSION_2_0)
    {
        std::cerr << "OpenGL 2.0 compatibility support is required.\n";
        return 1;
    }
    renderer.reset(new Renderer(1280, 800));
    if (!renderer->IsInitialized())
    {
        std::cerr << "렌더러 또는 한글 글꼴을 초기화하지 못했습니다. 셰이더 배포와 그래픽 지원을 "
                     "확인해 주세요.\n";
        renderer.reset();
        return 1;
    }
    game.reset(new ash::Game());
    monitor.Start();
    PublishMonitoring();
    glutSetOption(GLUT_ACTION_ON_WINDOW_CLOSE, GLUT_ACTION_GLUTMAINLOOP_RETURNS);
    glutIgnoreKeyRepeat(1);
    glutDisplayFunc(Display);
    glutReshapeFunc(Resize);
    glutKeyboardFunc(Down);
    glutKeyboardUpFunc(Up);
    glutSpecialFunc(Special);
    glutEntryFunc(Entry);
    glutVisibilityFunc(Visibility);
    glutCloseFunc(Close);
    previous = std::chrono::steady_clock::now();
    glutTimerFunc(16, Tick, 0);
    glutMainLoop();
    monitor.Stop();
    game.reset();
    renderer.reset();
    return 0;
}
