#include "../hdr/startup.h"
#include "../hdr/config.h"
#include "../hdr/toasts.h"
#include "../ext/imgui/imgui.h"
#include "../hdr/globals.h"

#include <Windows.h>
#include <d3d11.h>
#include <gdiplus.h>
#include <objidl.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")

namespace
{
    bool gActive = false;
    bool gSoundPlayed = false;
    bool gWelcomeToastSent = false;
    ULONGLONG gStartMs = 0;
    constexpr float kSplashDurationSec = 2.9f;

    std::vector<uint8_t> gStartupWav;
    ID3D11ShaderResourceView* gStartupImage = nullptr;
    ID3D11ShaderResourceView* gKoenigseggLogo = nullptr;
    ULONG_PTR gGdiPlusToken = 0;

    bool LoadEmbeddedImageIfNeeded(int resourceId, ID3D11ShaderResourceView*& output)
    {
        if (output || !Globals::Gui::pDevice)
            return output != nullptr;

        if (!gGdiPlusToken)
        {
            Gdiplus::GdiplusStartupInput input{};
            if (Gdiplus::GdiplusStartup(&gGdiPlusToken, &input, nullptr) != Gdiplus::Ok)
                return false;
        }

        HMODULE module = nullptr;
        if (!GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&Startup::Render), &module))
            return false;

        HRSRC resource = FindResourceA(module, MAKEINTRESOURCEA(resourceId), RT_RCDATA);
        HGLOBAL loaded = resource ? LoadResource(module, resource) : nullptr;
        const DWORD imageSize = resource ? SizeofResource(module, resource) : 0;
        if (!loaded || imageSize == 0)
            return false;

        HGLOBAL imageMemory = GlobalAlloc(GMEM_MOVEABLE, imageSize);
        if (!imageMemory)
            return false;
        void* destination = GlobalLock(imageMemory);
        if (!destination)
        {
            GlobalFree(imageMemory);
            return false;
        }
        std::memcpy(destination, LockResource(loaded), imageSize);
        GlobalUnlock(imageMemory);

        IStream* imageStream = nullptr;
        if (FAILED(CreateStreamOnHGlobal(imageMemory, TRUE, &imageStream)))
        {
            GlobalFree(imageMemory);
            return false;
        }
        Gdiplus::Bitmap bitmap(imageStream);
        imageStream->Release();
        if (bitmap.GetLastStatus() != Gdiplus::Ok)
            return false;

        const UINT width = bitmap.GetWidth();
        const UINT height = bitmap.GetHeight();
        if (!width || !height)
            return false;

        std::vector<uint32_t> pixels(static_cast<size_t>(width) * height);
        for (UINT y = 0; y < height; ++y)
            for (UINT x = 0; x < width; ++x)
            {
                Gdiplus::Color color{};
                bitmap.GetPixel(x, y, &color);
                const bool logo = resourceId == 118;
                pixels[static_cast<size_t>(y) * width + x] =
                    (static_cast<uint32_t>(logo ? 255 : color.GetBlue()) << 16) |
                    (static_cast<uint32_t>(logo ? 255 : color.GetGreen()) << 8) |
                    static_cast<uint32_t>(logo ? 255 : color.GetRed()) |
                    (static_cast<uint32_t>(color.GetAlpha()) << 24);
            }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = pixels.data();
        data.SysMemPitch = width * sizeof(uint32_t);

        ID3D11Texture2D* texture = nullptr;
        if (FAILED(Globals::Gui::pDevice->CreateTexture2D(&desc, &data, &texture)))
            return false;
        const HRESULT result = Globals::Gui::pDevice->CreateShaderResourceView(texture, nullptr, &output);
        texture->Release();
        return SUCCEEDED(result) && output != nullptr;
    }

    bool LoadStartupImageIfNeeded() { return LoadEmbeddedImageIfNeeded(117, gStartupImage); }
    bool LoadKoenigseggLogoIfNeeded() { return LoadEmbeddedImageIfNeeded(118, gKoenigseggLogo); }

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

    void* GetKoenigseggLogo()
    {
        return LoadKoenigseggLogoIfNeeded() ? reinterpret_cast<void*>(gKoenigseggLogo) : nullptr;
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
                Toasts::Push(Toasts::Type::Accent, "hpsInternalMenu", "Ready! Press INSERT to toggle menu.", 4.0f);
                gWelcomeToastSent = true;
            }
            return;
        }

        if (elapsed >= kSplashDurationSec)
        {
            gActive = false;
            if (!gWelcomeToastSent)
            {
                Toasts::Push(Toasts::Type::Accent, "hpsInternalMenu", "Ready! Press INSERT to toggle menu.", 4.0f);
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

        if (LoadKoenigseggLogoIfNeeded())
        {
            const float logoSize = (std::min)(180.f, screen.y * 0.25f);
            const ImVec2 logoMin(center.x - logoSize * 0.5f, center.y - logoSize * 0.5f - 92.f);
            const ImVec2 logoMax(logoMin.x + logoSize, logoMin.y + logoSize);
            draw->AddImage(reinterpret_cast<ImTextureID>(gKoenigseggLogo), logoMin, logoMax,
                ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), IM_COL32(255, 255, 255, static_cast<int>(225 * alpha)));
        }

        if (LoadStartupImageIfNeeded())
        {
            draw->AddImage(
                reinterpret_cast<ImTextureID>(gStartupImage),
                ImVec2(0.f, 0.f), screen,
                ImVec2(0.f, 0.f), ImVec2(1.f, 1.f),
                IM_COL32(255, 255, 255, static_cast<int>(105 * alpha)));
            draw->AddRectFilled(
                ImVec2(0.f, 0.f), screen,
                IM_COL32(4, 8, 16, static_cast<int>(145 * alpha)));
        }

        // Cinematic flight-deck backdrop inspired by the supplied aircraft
        // reference. It is drawn procedurally so the splash does not depend
        // on an external image path or a texture loader during injection.
        draw->AddRectFilled(
            ImVec2(0.f, 0.f),
            screen,
            IM_COL32(8, 14, 28, static_cast<int>(185 * alpha)));
        draw->AddRectFilledMultiColor(
            ImVec2(0.f, 0.f), ImVec2(screen.x, screen.y * 0.72f),
            IM_COL32(21, 48, 78, static_cast<int>(150 * alpha)),
            IM_COL32(63, 34, 61, static_cast<int>(140 * alpha)),
            IM_COL32(9, 17, 31, static_cast<int>(180 * alpha)),
            IM_COL32(18, 27, 45, static_cast<int>(180 * alpha)));
        draw->AddRectFilledMultiColor(
            ImVec2(0.f, screen.y * 0.60f), ImVec2(screen.x, screen.y),
            IM_COL32(239, 112, 54, static_cast<int>(44 * alpha)),
            IM_COL32(93, 42, 51, static_cast<int>(28 * alpha)),
            IM_COL32(8, 12, 22, static_cast<int>(190 * alpha)),
            IM_COL32(5, 8, 16, static_cast<int>(205 * alpha)));

        for (int band = 0; band < 5; ++band)
        {
            const float y = screen.y * (0.33f + band * 0.075f);
            draw->AddBezierCubic(
                ImVec2(-80.f, y + 12.f),
                ImVec2(screen.x * 0.28f, y - 24.f),
                ImVec2(screen.x * 0.70f, y + 28.f),
                ImVec2(screen.x + 80.f, y - 4.f),
                IM_COL32(226, 218, 214, static_cast<int>((20 - band * 2) * alpha)),
                18.f - band * 1.5f);
        }

        const float planeY = screen.y * 0.26f;
        const float planeX = center.x + 220.f;
        ImVec2 aircraft[] = {
            ImVec2(planeX - 92.f, planeY + 5.f), ImVec2(planeX - 34.f, planeY - 2.f),
            ImVec2(planeX - 8.f, planeY - 34.f), ImVec2(planeX + 5.f, planeY - 34.f),
            ImVec2(planeX + 2.f, planeY - 4.f), ImVec2(planeX + 86.f, planeY + 5.f),
            ImVec2(planeX + 2.f, planeY + 12.f), ImVec2(planeX - 20.f, planeY + 44.f),
            ImVec2(planeX - 31.f, planeY + 43.f), ImVec2(planeX - 34.f, planeY + 13.f),
            ImVec2(planeX - 92.f, planeY + 10.f)
        };
        draw->AddConvexPolyFilled(aircraft, static_cast<int>(_countof(aircraft)),
            IM_COL32(4, 7, 13, static_cast<int>(150 * alpha)));
        draw->AddLine(ImVec2(planeX - 88.f, planeY + 8.f), ImVec2(planeX + 80.f, planeY + 7.f),
            IM_COL32(255, 176, 83, static_cast<int>(80 * alpha)), 1.2f);

        const float cardW = 520.f;
        const float cardH = 226.f;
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
        const float textX = c0.x + 112.f;
        draw->AddText(font, 32.f, ImVec2(textX, c0.y + 36.f), IM_COL32(246, 248, 255, static_cast<int>(255 * alpha)), "hpsInternalMenu");
        draw->AddText(font, 12.f, ImVec2(textX, c0.y + 72.f),
            IM_COL32(111, 190, 238, static_cast<int>(220 * alpha)), "INTERNAL CONTROL DECK");

        // Subtitle + version pill
        draw->AddText(
            font,
            15.f,
            ImVec2(textX, c0.y + 91.f),
            IM_COL32(180, 192, 215, static_cast<int>(235 * alpha)),
            "v117 Remastered  |  Banana Shooter Internal  |  <3 from hpcomputers");

        // Status text
        const char* statusMsg = "Initializing hooks & modules...";
        if (smoothProg > 0.78f)
            statusMsg = "Ready! Press INSERT to toggle menu";
        else if (smoothProg > 0.40f)
            statusMsg = "Loading themes, HUD & network monitor...";

        draw->AddText(
            font,
            14.f,
            ImVec2(c0.x + 28.f, c1.y - 58.f),
            IM_COL32(195, 205, 225, static_cast<int>(220 * alpha)),
            statusMsg);

        // Progress bar
        const float barX0 = c0.x + 28.f;
        const float barX1 = c1.x - 28.f;
        const float barY0 = c1.y - 32.f;
        const float barY1 = c1.y - 22.f;
        draw->AddRectFilled(ImVec2(barX0, barY0), ImVec2(barX1, barY1), IM_COL32(255, 255, 255, static_cast<int>(24 * alpha)), 4.f);
        draw->AddRectFilled(ImVec2(barX0, barY0), ImVec2(barX0 + (barX1 - barX0) * smoothProg, barY1), accentCol, 4.f);
    }
}
