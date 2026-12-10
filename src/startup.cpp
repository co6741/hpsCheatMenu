#include "../hdr/startup.h"
#include "../hdr/config.h"
#include "../hdr/toasts.h"
#include "../ext/imgui/imgui.h"

#include <Windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
    bool gActive = false;
    bool gSoundPlayed = false;
    bool gWelcomeToastSent = false;
    ULONGLONG gStartMs = 0;
    constexpr float kSplashDurationSec = 2.9f;

    std::vector<uint8_t> gStartupWav;

    void BuildStartupWavIfNeeded()
    {
        if (!gStartupWav.empty())
            return;

        constexpr uint32_t sampleRate = 44100;
        constexpr float totalSec = 1.35f;
        const uint32_t numSamples = static_cast<uint32_t>(sampleRate * totalSec);
        const uint32_t dataSize = numSamples * sizeof(int16_t);
        const uint32_t fileSize = 44 + dataSize;

        gStartupWav.resize(fileSize);
        auto writeU32 = [&](size_t offset, uint32_t val) {
            std::memcpy(&gStartupWav[offset], &val, sizeof(val));
        };
        auto writeU16 = [&](size_t offset, uint16_t val) {
            std::memcpy(&gStartupWav[offset], &val, sizeof(val));
        };

        std::memcpy(&gStartupWav[0], "RIFF", 4);
        writeU32(4, fileSize - 8);
        std::memcpy(&gStartupWav[8], "WAVE", 4);
        std::memcpy(&gStartupWav[12], "fmt ", 4);
        writeU32(16, 16);
        writeU16(20, 1);              // PCM
        writeU16(22, 1);              // Mono
        writeU32(24, sampleRate);
        writeU32(28, sampleRate * 2); // Byte rate
        writeU16(32, 2);              // Block align
        writeU16(34, 16);             // Bits per sample
        std::memcpy(&gStartupWav[36], "data", 4);
        writeU32(40, dataSize);

        // Warm futuristic startup arpeggio: C5, E5, G5, B5, C6
        struct Note { float freq; float startSec; float decay; float amp; };
        const Note notes[] = {
            { 523.25f, 0.00f, 3.8f, 0.24f },
            { 659.25f, 0.09f, 3.6f, 0.22f },
            { 783.99f, 0.18f, 3.4f, 0.22f },
            { 987.77f, 0.27f, 3.0f, 0.20f },
            { 1046.50f, 0.36f, 2.2f, 0.28f }
        };

        int16_t* pcm = reinterpret_cast<int16_t*>(&gStartupWav[44]);
        constexpr float twoPi = 6.28318530718f;
        for (uint32_t i = 0; i < numSamples; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
            float sample = 0.f;
            for (const auto& n : notes)
            {
                if (t < n.startSec)
                    continue;
                const float dt = t - n.startSec;
                const float attack = (std::min)(1.f, dt / 0.012f);
                const float env = attack * expf(-dt * n.decay);
                const float fundamental = sinf(twoPi * n.freq * dt);
                const float harmonic = 0.25f * sinf(twoPi * (n.freq * 2.f) * dt);
                sample += (fundamental + harmonic) * env * n.amp;
            }
            sample = (std::max)(-0.95f, (std::min)(0.95f, sample));
            pcm[i] = static_cast<int16_t>(sample * 32767.f);
        }
    }
}

namespace Startup
{
    void PlayStartupSound()
    {
        BuildStartupWavIfNeeded();
        if (!gStartupWav.empty())
        {
            PlaySoundA(reinterpret_cast<LPCSTR>(gStartupWav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
        }
    }

    void Trigger()
    {
        gActive = true;
        gSoundPlayed = false;
        gWelcomeToastSent = false;
        gStartMs = GetTickCount64();
        if (Config::startup_sound)
        {
            PlayStartupSound();
            gSoundPlayed = true;
        }
    }

    bool IsActive()
    {
        return gActive;
    }

    void Render()
    {
        if (!gActive)
            return;

        const ULONGLONG now = GetTickCount64();
        const float elapsed = static_cast<float>(now - gStartMs) * 0.001f;

        if (!gSoundPlayed && Config::startup_sound)
        {
            PlayStartupSound();
            gSoundPlayed = true;
        }

        // Allow early dismiss with Space / Enter / Escape after 0.35s
        if (elapsed > 0.35f &&
            (ImGui::IsKeyPressed(ImGuiKey_Space) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape)))
        {
            gActive = false;
            if (!gWelcomeToastSent)
            {
                Toasts::Push(Toasts::Type::Accent, "HP's Menu", "Ready! Press INSERT to toggle menu.", 4.0f);
                gWelcomeToastSent = true;
            }
            return;
        }

        if (elapsed >= kSplashDurationSec)
        {
            gActive = false;
            if (!gWelcomeToastSent)
            {
                Toasts::Push(Toasts::Type::Accent, "HP's Menu", "Ready! Press INSERT to toggle menu.", 4.0f);
                gWelcomeToastSent = true;
            }
            return;
        }

        const float fadeIn = (std::min)(1.f, elapsed / 0.35f);
        const float fadeOut = (std::min)(1.f, (kSplashDurationSec - elapsed) / 0.45f);
        const float alpha = fadeIn * fadeOut;
        const float progress = (std::min)(1.f, elapsed / (kSplashDurationSec - 0.35f));
        const float smoothProg = progress * progress * (3.f - 2.f * progress);

        const ImGuiIO& io = ImGui::GetIO();
        const ImGuiStyle& style = ImGui::GetStyle();
        ImDrawList* draw = ImGui::GetForegroundDrawList();
        if (!draw)
            return;

        const ImVec2 screen = io.DisplaySize;
        const ImVec2 center(screen.x * 0.5f, screen.y * 0.5f);

        // Subtle full-screen vignette backdrop
        draw->AddRectFilled(
            ImVec2(0.f, 0.f),
            screen,
            IM_COL32(6, 8, 14, static_cast<int>(155 * alpha)));

        const float cardW = 440.f;
        const float cardH = 196.f;
        const float slideY = (1.f - fadeIn) * 18.f;
        const ImVec2 c0(center.x - cardW * 0.5f, center.y - cardH * 0.5f + slideY);
        const ImVec2 c1(center.x + cardW * 0.5f, center.y + cardH * 0.5f + slideY);

        const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
        const ImVec4 bg = style.Colors[ImGuiCol_WindowBg];
        const ImU32 cardBg = ImGui::ColorConvertFloat4ToU32(ImVec4(bg.x * 0.90f, bg.y * 0.90f, bg.z * 0.90f, 0.96f * alpha));
        const ImU32 accentCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, alpha));
        const ImU32 glowCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.20f * alpha));
        const ImU32 borderCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.65f * alpha));

        // Outer glow + card body
        draw->AddRectFilled(ImVec2(c0.x - 4.f, c0.y - 4.f), ImVec2(c1.x + 4.f, c1.y + 4.f), glowCol, 16.f);
        draw->AddRectFilled(c0, c1, cardBg, 14.f);
        draw->AddRect(c0, c1, borderCol, 14.f, 0, 1.5f);

        // Top accent highlight bar
        draw->AddRectFilled(ImVec2(c0.x + 24.f, c0.y), ImVec2(c1.x - 24.f, c0.y + 3.f), accentCol, 2.f);

        // Animated emblem ring on the left
        const ImVec2 iconCenter(c0.x + 56.f, c0.y + 72.f);
        const float pulseR = 24.f + 3.f * sinf(elapsed * 5.f);
        draw->AddCircleFilled(iconCenter, pulseR, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.14f * alpha)), 32);
        draw->AddCircle(iconCenter, 22.f, borderCol, 32, 2.f);
        const float rot = elapsed * 3.4f;
        draw->PathClear();
        draw->PathArcTo(iconCenter, 28.f, rot, rot + 2.2f, 24);
        draw->PathStroke(accentCol, 0, 2.5f);

        ImFont* font = ImGui::GetFont();
        const ImVec2 hpSize = font->CalcTextSizeA(22.f, FLT_MAX, 0.f, "HP");
        draw->AddText(font, 22.f, ImVec2(iconCenter.x - hpSize.x * 0.5f, iconCenter.y - hpSize.y * 0.5f), accentCol, "HP");

        // Title: "HP's Menu"
        const float textX = c0.x + 104.f;
        draw->AddText(font, 32.f, ImVec2(textX, c0.y + 38.f), IM_COL32(246, 248, 255, static_cast<int>(255 * alpha)), "HP's Menu");

        // Subtitle + version pill
        draw->AddText(
            font,
            15.f,
            ImVec2(textX, c0.y + 76.f),
            IM_COL32(180, 192, 215, static_cast<int>(235 * alpha)),
            "v117 Remastered  |  Banana Shooter Internal");

        // Status text
        const char* statusMsg = "Initializing hooks & modules...";
        if (smoothProg > 0.78f)
            statusMsg = "Ready! Press INSERT to toggle menu";
        else if (smoothProg > 0.40f)
            statusMsg = "Loading themes, HUD & network monitor...";

        draw->AddText(
            font,
            14.f,
            ImVec2(c0.x + 28.f, c1.y - 54.f),
            IM_COL32(195, 205, 225, static_cast<int>(220 * alpha)),
            statusMsg);

        // Progress bar
        const float barX0 = c0.x + 28.f;
        const float barX1 = c1.x - 28.f;
        const float barY0 = c1.y - 30.f;
        const float barY1 = c1.y - 22.f;
        draw->AddRectFilled(ImVec2(barX0, barY0), ImVec2(barX1, barY1), IM_COL32(255, 255, 255, static_cast<int>(24 * alpha)), 4.f);
        draw->AddRectFilled(ImVec2(barX0, barY0), ImVec2(barX0 + (barX1 - barX0) * smoothProg, barY1), accentCol, 4.f);
    }
}
