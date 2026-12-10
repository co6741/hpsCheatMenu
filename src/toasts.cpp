#include "../hdr/toasts.h"
#include "../hdr/config.h"
#include "../ext/imgui/imgui.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace
{
    struct ToastEntry
    {
        Toasts::Type type{ Toasts::Type::Info };
        char title[64]{};
        char message[160]{};
        ULONGLONG createdMs{ 0 };
        float durationSec{ 3.8f };
    };

    std::mutex gToastMutex;
    std::vector<ToastEntry> gToasts;

    ImVec4 AccentForType(Toasts::Type type, const ImGuiStyle& style)
    {
        if (Config::banana_mode)
        {
            const float hue = fmodf(static_cast<float>(ImGui::GetTime()) * 0.18f, 1.0f);
            return ImColor::HSV(hue, 0.82f, 1.0f);
        }

        switch (type)
        {
        case Toasts::Type::Success: return ImVec4(0.22f, 0.86f, 0.48f, 1.f);
        case Toasts::Type::Warning: return ImVec4(0.98f, 0.72f, 0.18f, 1.f);
        case Toasts::Type::Error:   return ImVec4(0.96f, 0.28f, 0.32f, 1.f);
        case Toasts::Type::Accent:  return style.Colors[ImGuiCol_CheckMark];
        case Toasts::Type::VoteKick: return ImVec4(0.86f, 0.28f, 1.00f, 1.f);
        case Toasts::Type::Info:
        default:                    return ImVec4(0.30f, 0.72f, 1.00f, 1.f);
        }
    }

    const char* TagForType(Toasts::Type type)
    {
        switch (type)
        {
        case Toasts::Type::Success: return "OK";
        case Toasts::Type::Warning: return "WARN";
        case Toasts::Type::Error:   return "ALERT";
        case Toasts::Type::Accent:  return "HP";
        case Toasts::Type::VoteKick: return "VOTE";
        case Toasts::Type::Info:
        default:                    return "INFO";
        }
    }

    void PlayToastSound(Toasts::Type type)
    {
        const char* alias = "SystemAsterisk";
        unsigned frequency = 720;
        switch (type)
        {
        case Toasts::Type::Success: alias = "SystemNotification"; frequency = 880; break;
        case Toasts::Type::Warning: alias = "SystemExclamation"; frequency = 560; break;
        case Toasts::Type::Error:   alias = "SystemHand"; frequency = 420; break;
        case Toasts::Type::Accent:  alias = "SystemNotification"; frequency = 760; break;
        case Toasts::Type::VoteKick: alias = "SystemExclamation"; frequency = 640; break;
        case Toasts::Type::Info:
        default:                    break;
        }

        // Prefer the user's Windows notification sound. Some systems have no
        // registered aliases, so fall back to a short tone on a worker thread.
        if (!PlaySoundA(alias, nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT))
        {
            std::thread([frequency]() { Beep(frequency, 75); }).detach();
        }
    }
}

namespace Toasts
{
    void Push(Type type, const char* title, const char* message, float durationSec)
    {
        if (!Config::toasts_enabled)
            return;

        if (Config::toast_sound)
            PlayToastSound(type);

        ToastEntry entry{};
        entry.type = type;
        entry.createdMs = GetTickCount64();
        entry.durationSec = durationSec > 0.f ? durationSec : (std::max)(1.5f, Config::Values::toast_duration);
        std::snprintf(entry.title, sizeof(entry.title), "%s", title ? title : "");
        std::snprintf(entry.message, sizeof(entry.message), "%s", message ? message : "");

        std::lock_guard<std::mutex> lock(gToastMutex);
        if (gToasts.size() >= 12)
            gToasts.erase(gToasts.begin());
        gToasts.push_back(entry);
    }

    void Clear()
    {
        std::lock_guard<std::mutex> lock(gToastMutex);
        gToasts.clear();
    }

    void Render()
    {
        if (!Config::toasts_enabled)
            return;

        std::vector<ToastEntry> snapshot;
        const ULONGLONG now = GetTickCount64();
        {
            std::lock_guard<std::mutex> lock(gToastMutex);
            gToasts.erase(
                std::remove_if(gToasts.begin(), gToasts.end(), [now](const ToastEntry& t) {
                    const float elapsed = static_cast<float>(now - t.createdMs) * 0.001f;
                    return elapsed >= t.durationSec;
                }),
                gToasts.end());
            snapshot = gToasts;
        }

        if (snapshot.empty())
            return;

        const ImGuiIO& io = ImGui::GetIO();
        const ImGuiStyle& style = ImGui::GetStyle();
        ImDrawList* draw = ImGui::GetForegroundDrawList();
        if (!draw)
            return;

        const float marginX = 18.f;
        const float marginY = 18.f;
        const float toastW = 305.f;
        const float padX = 14.f;
        const float padY = 10.f;
        const float gap = 8.f;
        const bool bottomUp = (Config::toast_position == 1);

        float cursorY = bottomUp ? (io.DisplaySize.y - marginY) : marginY;
        const size_t maxVisible = 6;
        const size_t startIdx = snapshot.size() > maxVisible ? (snapshot.size() - maxVisible) : 0;

        for (size_t i = snapshot.size(); i > startIdx; --i)
        {
            const ToastEntry& t = snapshot[i - 1];
            const float elapsed = static_cast<float>(now - t.createdMs) * 0.001f;
            const float remaining = (std::max)(0.f, t.durationSec - elapsed);
            const float lifeFrac = (std::max)(0.f, (std::min)(1.f, remaining / t.durationSec));

            const float fadeIn = (std::min)(1.f, elapsed / 0.22f);
            const float fadeOut = (std::min)(1.f, remaining / 0.30f);
            const float alpha = fadeIn * fadeOut;
            const float ease = 1.f - powf(1.f - fadeIn, 3.f);
            const float slideOffset = (1.f - ease) * 48.f;

            const ImVec2 titleSize = ImGui::CalcTextSize(t.title);
            const ImVec2 msgSize = t.message[0]
                ? ImGui::CalcTextSize(t.message, nullptr, false, toastW - padX * 2.f - 10.f)
                : ImVec2(0.f, 0.f);
            const float toastH = padY * 2.f + titleSize.y + (t.message[0] ? (4.f + msgSize.y) : 0.f) + 4.f;

            const float x0 = io.DisplaySize.x - marginX - toastW + slideOffset;
            const float y0 = bottomUp ? (cursorY - toastH) : cursorY;
            const float x1 = x0 + toastW;
            const float y1 = y0 + toastH;

            const ImVec4 accentVec = AccentForType(t.type, style);
            const ImVec4 bgVec = style.Colors[ImGuiCol_WindowBg];
            const ImU32 bgCol = ImGui::ColorConvertFloat4ToU32(ImVec4(bgVec.x * 0.85f, bgVec.y * 0.85f, bgVec.z * 0.85f, 0.94f * alpha));
            const ImU32 borderCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accentVec.x, accentVec.y, accentVec.z, 0.45f * alpha));
            const ImU32 accentCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accentVec.x, accentVec.y, accentVec.z, alpha));
            const ImU32 titleCol = ImGui::ColorConvertFloat4ToU32(ImVec4(0.96f, 0.97f, 1.0f, alpha));
            const ImU32 msgCol = ImGui::ColorConvertFloat4ToU32(ImVec4(0.76f, 0.80f, 0.88f, alpha));
            const ImU32 trackCol = ImGui::ColorConvertFloat4ToU32(ImVec4(1.f, 1.f, 1.f, 0.08f * alpha));

            draw->AddRectFilled(ImVec2(x0 + 2.f, y0 + 3.f), ImVec2(x1 + 2.f, y1 + 3.f), IM_COL32(0, 0, 0, static_cast<int>(110 * alpha)), 8.f);
            draw->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), bgCol, 8.f);
            draw->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), borderCol, 8.f, 0, 1.2f);

            // Left accent stripe
            draw->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + 4.f, y1), accentCol, 8.f, ImDrawFlags_RoundCornersLeft);

            // Tag pill
            const char* tag = TagForType(t.type);
            const ImVec2 tagSize = ImGui::CalcTextSize(tag);
            const float tagW = tagSize.x + 10.f;
            const float tagX = x1 - padX - tagW;
            const float tagY = y0 + padY - 1.f;
            draw->AddRectFilled(
                ImVec2(tagX, tagY),
                ImVec2(tagX + tagW, tagY + tagSize.y + 2.f),
                ImGui::ColorConvertFloat4ToU32(ImVec4(accentVec.x, accentVec.y, accentVec.z, 0.20f * alpha)),
                4.f);
            draw->AddText(ImVec2(tagX + 5.f, tagY + 1.f), accentCol, tag);

            // Title and message
            draw->AddText(ImVec2(x0 + padX, y0 + padY), titleCol, t.title);
            if (t.message[0])
            {
                draw->AddText(
                    ImGui::GetFont(),
                    ImGui::GetFontSize(),
                    ImVec2(x0 + padX, y0 + padY + titleSize.y + 4.f),
                    msgCol,
                    t.message,
                    nullptr,
                    toastW - padX * 2.f - 4.f);
            }

            // Lifetime progress bar at bottom
            const float barY0 = y1 - 3.f;
            draw->AddRectFilled(ImVec2(x0 + 4.f, barY0), ImVec2(x1 - 2.f, y1 - 1.f), trackCol, 2.f);
            draw->AddRectFilled(ImVec2(x0 + 4.f, barY0), ImVec2(x0 + 4.f + (toastW - 6.f) * lifeFrac, y1 - 1.f), accentCol, 2.f);

            cursorY = bottomUp ? (y0 - gap) : (y1 + gap);
        }
    }
}
