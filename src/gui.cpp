#include "../hdr/gui.h"
#include "../hdr/globals.h"
#include "../hdr/config.h"
#include "../hdr/minimap.h"
#include "../hdr/hax.h"
#include "../hdr/toasts.h"
#include "../hdr/startup.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <commdlg.h>
#include <shellapi.h>
#include <urlmon.h>

#pragma comment(lib, "urlmon.lib")

static ImFont* gMenuFonts[6] = {};
static const char* kThemeNames[] = {
    "Midnight Blue",
    "Obsidian",
    "Purple Haze",
    "Emerald",
    "Crimson",
    "Sunset",
    "Ocean",
    "Rose",
    "Monochrome",
    "Cyber",
    "Amethyst Gold",
    "Neon Pulse [Pulse]",
    "Mace Pulse [Pulse]",
    "Synthwave [Pulse]",
    "Plasma Wave [Pulse]",
    "Inferno [Pulse]",
    "Aurora [Pulse]",
    "RGB Chroma [Pulse]",
    "Windows 7 Aero",
    "Koenigsegg Naked Carbon",
    "Jesko Menu [Easter Egg]"
};
static const char* kFontNames[] = { "Default", "Arial", "Consolas", "Courier New", "Segoe UI", "Tahoma" };
static const char* kFireRatePresetNames[] = { "Manual", "Fast", "Very fast", "24.0" };
static const char* kToastPositions[] = { "Top Right", "Bottom Right" };

static void InstallUnityExplorerPackage()
{
    char gamePath[MAX_PATH]{};
    const DWORD length = GetModuleFileNameA(nullptr, gamePath, sizeof(gamePath));
    if (!length || length >= sizeof(gamePath))
    {
        Toasts::Push(Toasts::Type::Error, "UnityExplorer", "Could not locate the game folder.", 4.0f);
        return;
    }

    std::string gameDir(gamePath, length);
    const size_t slash = gameDir.find_last_of("\\/");
    gameDir = slash == std::string::npos ? "." : gameDir.substr(0, slash);
    const std::string loaderDll = gameDir + "\\version.dll";
    const bool loaderPresent = GetFileAttributesA(loaderDll.c_str()) != INVALID_FILE_ATTRIBUTES;

    CreateDirectoryA((gameDir + "\\Mods").c_str(), nullptr);
    CreateDirectoryA((gameDir + "\\UserLibs").c_str(), nullptr);

    char tempPath[MAX_PATH]{};
    GetTempPathA(sizeof(tempPath), tempPath);
    const std::string archive = std::string(tempPath) + "hpsInternalMenu_UnityExplorer.zip";
    const HRESULT download = URLDownloadToFileA(nullptr,
        "https://github.com/sinai-dev/UnityExplorer/releases/latest/download/UnityExplorer.MelonLoader.IL2CPP.zip",
        archive.c_str(), 0, nullptr);
    if (FAILED(download))
    {
        Toasts::Push(Toasts::Type::Error, "UnityExplorer", "Official package download failed.", 4.0f);
        return;
    }

    std::string command = "-NoProfile -ExecutionPolicy Bypass -Command \"Expand-Archive -LiteralPath '" +
        archive + "' -DestinationPath '" + gameDir + "' -Force\"";
    SHELLEXECUTEINFOA exec{};
    exec.cbSize = sizeof(exec);
    exec.fMask = SEE_MASK_NOCLOSEPROCESS;
    exec.lpVerb = "open";
    exec.lpFile = "powershell.exe";
    exec.lpParameters = command.c_str();
    exec.nShow = SW_HIDE;
    if (!ShellExecuteExA(&exec))
    {
        Toasts::Push(Toasts::Type::Error, "UnityExplorer", "Could not unpack the official package.", 4.0f);
        return;
    }
    if (exec.hProcess)
        CloseHandle(exec.hProcess);

    if (!loaderPresent)
    {
        const std::string installer = std::string(tempPath) + "MelonLoader.Installer.exe";
        const HRESULT installerDownload = URLDownloadToFileA(nullptr,
            "https://github.com/LavaGang/MelonLoader/releases/latest/download/MelonLoader.Installer.exe",
            installer.c_str(), 0, nullptr);
        if (SUCCEEDED(installerDownload))
        {
            ShellExecuteA(nullptr, "open", installer.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            Toasts::Push(Toasts::Type::Warning, "UnityExplorer", "MelonLoader installer opened. Select Banana Shooter, install, then restart.", 7.0f);
        }
        else
        {
            ShellExecuteA(nullptr, "open", "https://github.com/LavaGang/MelonLoader/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
            Toasts::Push(Toasts::Type::Warning, "UnityExplorer", "Installer download failed; official release page opened.", 6.0f);
        }
    }
    else
    {
        Toasts::Push(Toasts::Type::Success, "UnityExplorer", "Official IL2CPP package installed. Restart the game.", 5.0f);
    }
}

static void DisableAllModules()
{
    for (bool* option : Config::conf)
        *option = false;

    // These HUD/event switches are intentionally outside Config::conf because
    // they are presentation settings, but Disable All must also stop their
    // runtime callbacks.
    Config::show_fps = false;
    Config::toast_player_events = false;
    Config::toast_network_events = false;
    Toasts::Clear();
}

static ImVec4 LerpColor(const ImVec4& a, const ImVec4& b, float t)
{
    return ImVec4(
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
        a.w + (b.w - a.w) * t);
}

static ImVec4 Cycle3Colors(const ImVec4& c0, const ImVec4& c1, const ImVec4& c2, float phase)
{
    const float p = fmodf(phase, 3.f);
    if (p < 1.f)
        return LerpColor(c0, c1, p);
    if (p < 2.f)
        return LerpColor(c1, c2, p - 1.f);
    return LerpColor(c2, c0, p - 2.f);
}

static bool IsPulsingTheme(int theme)
{
    return theme >= 11 && theme < IM_ARRAYSIZE(kThemeNames);
}

static constexpr int kWindows7AeroTheme = 18;
static constexpr int kNakedCarbonTheme = 19;
static constexpr int kJeskoTheme = 20;

static bool ContainsCaseInsensitive(const char* haystack, const char* needle)
{
    if (!needle || needle[0] == '\0')
        return true;
    if (!haystack)
        return false;
    std::string h(haystack);
    std::string n(needle);
    for (char& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return h.find(n) != std::string::npos;
}

static void ApplyFireRatePreset(int preset)
{
    Config::fire_rate_preset = preset;
    if (preset <= 0)
        return;
    Config::fast_firerate = true;
    Config::Values::firerate = preset == 1 ? 12.f : (preset == 2 ? 18.f : 24.f);
}

static void ChooseHitmarkerSound()
{
    OPENFILENAMEA dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = "Audio files\0*.wav;*.mp3;*.ogg\0WAV files\0*.wav\0MP3 files\0*.mp3\0OGG files\0*.ogg\0All files\0*.*\0";
    dialog.lpstrFile = Config::hitmarker_sound_path;
    dialog.nMaxFile = sizeof(Config::hitmarker_sound_path);
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&dialog))
        Config::hitmarker_sound = true;
}

static void ApplyTheme(ImGuiStyle& style, int theme)
{
    ImGui::StyleColorsDark(&style);

    const ImVec4 staticBgs[] = {
        {0.055f, 0.068f, 0.095f, 0.97f}, // Midnight Blue
        {0.032f, 0.034f, 0.042f, 0.98f}, // Obsidian
        {0.085f, 0.042f, 0.135f, 0.97f}, // Purple Haze
        {0.035f, 0.095f, 0.075f, 0.97f}, // Emerald
        {0.125f, 0.035f, 0.045f, 0.97f}, // Crimson
        {0.135f, 0.058f, 0.028f, 0.97f}, // Sunset
        {0.030f, 0.085f, 0.135f, 0.97f}, // Ocean
        {0.125f, 0.042f, 0.088f, 0.97f}, // Rose
        {0.085f, 0.085f, 0.092f, 0.97f}, // Monochrome
        {0.024f, 0.068f, 0.085f, 0.97f}, // Cyber
        {0.075f, 0.045f, 0.110f, 0.97f}  // Amethyst Gold
    };
    const ImVec4 staticAccents[] = {
        {0.26f, 0.70f, 1.00f, 1.f}, // Midnight Blue
        {0.78f, 0.80f, 0.86f, 1.f}, // Obsidian
        {0.72f, 0.34f, 1.00f, 1.f}, // Purple Haze
        {0.20f, 0.88f, 0.54f, 1.f}, // Emerald
        {1.00f, 0.28f, 0.30f, 1.f}, // Crimson
        {1.00f, 0.56f, 0.20f, 1.f}, // Sunset
        {0.18f, 0.74f, 1.00f, 1.f}, // Ocean
        {1.00f, 0.34f, 0.68f, 1.f}, // Rose
        {0.86f, 0.86f, 0.90f, 1.f}, // Monochrome
        {0.12f, 0.98f, 0.84f, 1.f}, // Cyber
        {0.98f, 0.78f, 0.24f, 1.f}  // Amethyst Gold
    };

    const int count = IM_ARRAYSIZE(kThemeNames);
    const int index = (theme < 0 || theme >= count) ? 0 : theme;
    const float t = static_cast<float>(ImGui::GetTime()) * Config::Values::theme_pulse_speed;
    const float wave = 0.5f + 0.5f * sinf(t * 2.2f);

    ImVec4 bg(0.055f, 0.068f, 0.095f, 0.97f);
    ImVec4 accent(0.26f, 0.70f, 1.00f, 1.f);
    float borderPulse = 0.42f;

    if (index < 11)
    {
        bg = staticBgs[index];
        accent = staticAccents[index];
    }
    else
    {
        borderPulse = 0.35f + 0.45f * wave;
        switch (index)
        {
        case 11: // Neon Pulse
            bg = LerpColor(ImVec4(0.03f, 0.06f, 0.11f, 0.97f), ImVec4(0.10f, 0.03f, 0.10f, 0.97f), wave);
            accent = LerpColor(ImVec4(0.12f, 0.92f, 1.00f, 1.f), ImVec4(1.00f, 0.22f, 0.72f, 1.f), wave);
            break;
        case 12: // Mace Pulse
            bg = ImVec4(0.045f, 0.035f, 0.075f, 0.97f);
            accent = Cycle3Colors(
                ImVec4(0.95f, 0.95f, 1.00f, 1.f),
                ImVec4(0.62f, 0.20f, 0.98f, 1.f),
                ImVec4(0.32f, 0.14f, 0.55f, 1.f),
                t * 0.85f);
            break;
        case 13: // Synthwave
            bg = LerpColor(ImVec4(0.09f, 0.03f, 0.12f, 0.97f), ImVec4(0.13f, 0.04f, 0.08f, 0.97f), wave);
            accent = LerpColor(ImVec4(1.00f, 0.45f, 0.15f, 1.f), ImVec4(1.00f, 0.18f, 0.65f, 1.f), wave);
            break;
        case 14: // Plasma Wave
            bg = LerpColor(ImVec4(0.02f, 0.08f, 0.10f, 0.97f), ImVec4(0.04f, 0.04f, 0.14f, 0.97f), wave);
            accent = LerpColor(ImVec4(0.10f, 0.96f, 0.76f, 1.f), ImVec4(0.42f, 0.48f, 1.00f, 1.f), wave);
            break;
        case 15: // Inferno
            bg = LerpColor(ImVec4(0.10f, 0.025f, 0.025f, 0.97f), ImVec4(0.14f, 0.055f, 0.02f, 0.97f), wave);
            accent = LerpColor(ImVec4(1.00f, 0.22f, 0.18f, 1.f), ImVec4(1.00f, 0.76f, 0.18f, 1.f), wave);
            break;
        case 16: // Aurora
            bg = ImVec4(0.03f, 0.065f, 0.085f, 0.97f);
            accent = Cycle3Colors(
                ImVec4(0.18f, 0.92f, 0.58f, 1.f),
                ImVec4(0.20f, 0.78f, 1.00f, 1.f),
                ImVec4(0.68f, 0.36f, 1.00f, 1.f),
                t * 0.65f);
            break;
        case 17: // RGB Chroma
        {
            const float hue = fmodf(t * 0.22f, 1.f);
            accent = ImColor::HSV(hue, 0.82f, 1.00f);
            bg = ImVec4(0.045f + accent.x * 0.03f, 0.045f + accent.y * 0.03f, 0.055f + accent.z * 0.03f, 0.97f);
            break;
        }
        case kWindows7AeroTheme:
            bg = LerpColor(ImVec4(0.055f, 0.11f, 0.19f, 0.94f), ImVec4(0.12f, 0.25f, 0.42f, 0.94f), 0.35f + wave * 0.25f);
            accent = LerpColor(ImVec4(0.28f, 0.70f, 1.00f, 1.f), ImVec4(0.72f, 0.92f, 1.00f, 1.f), wave);
            borderPulse = 0.45f + 0.30f * wave;
            break;
        case kNakedCarbonTheme:
            bg = LerpColor(ImVec4(0.018f, 0.020f, 0.024f, 0.98f), ImVec4(0.075f, 0.082f, 0.095f, 0.98f), wave * 0.28f);
            accent = ImVec4(0.78f, 0.82f, 0.88f, 1.f);
            borderPulse = 0.46f;
            break;
        case kJeskoTheme:
            bg = LerpColor(ImVec4(0.008f, 0.008f, 0.012f, 0.98f), ImVec4(0.16f, 0.006f, 0.012f, 0.98f), wave);
            accent = LerpColor(ImVec4(0.38f, 0.015f, 0.025f, 1.f), ImVec4(1.00f, 0.08f, 0.12f, 1.f), wave);
            borderPulse = 0.42f + 0.48f * wave;
            break;
        default:
        {
            const float hue = fmodf(t * 0.22f, 1.f);
            accent = ImColor::HSV(hue, 0.82f, 1.00f);
            bg = ImVec4(0.045f + accent.x * 0.03f, 0.045f + accent.y * 0.03f, 0.055f + accent.z * 0.03f, 0.97f);
            break;
        }
        }
    }

    style.WindowRounding = 10.f;
    style.ChildRounding = 8.f;
    style.FrameRounding = 6.f;
    style.PopupRounding = 8.f;
    style.GrabRounding = 6.f;
    style.ScrollbarRounding = 6.f;
    style.TabRounding = 6.f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(14.f, 14.f);
    style.FramePadding = ImVec2(10.f, 6.f);
    style.ItemSpacing = ImVec2(9.f, 7.f);
    style.ScrollbarSize = 10.f;

    style.Colors[ImGuiCol_WindowBg] = bg;
    style.Colors[ImGuiCol_PopupBg] = ImVec4(bg.x * 0.92f, bg.y * 0.92f, bg.z * 0.92f, 0.98f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(bg.x * 0.72f, bg.y * 0.72f, bg.z * 0.72f, 0.90f);
    style.Colors[ImGuiCol_TitleBg] = ImVec4(bg.x * 1.15f, bg.y * 1.15f, bg.z * 1.15f, 1.f);
    style.Colors[ImGuiCol_TitleBgActive] = ImVec4(accent.x * 0.35f + bg.x * 0.65f, accent.y * 0.35f + bg.y * 0.65f, accent.z * 0.35f + bg.z * 0.65f, 1.f);
    style.Colors[ImGuiCol_Button] = ImVec4(accent.x * 0.24f + bg.x * 0.76f, accent.y * 0.24f + bg.y * 0.76f, accent.z * 0.24f + bg.z * 0.76f, 1.f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(accent.x * 0.75f, accent.y * 0.75f, accent.z * 0.75f, 1.f);
    style.Colors[ImGuiCol_ButtonActive] = accent;
    style.Colors[ImGuiCol_FrameBg] = ImVec4(1.f, 1.f, 1.f, 0.06f);
    style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(accent.x, accent.y, accent.z, 0.20f);
    style.Colors[ImGuiCol_FrameBgActive] = ImVec4(accent.x, accent.y, accent.z, 0.32f);
    style.Colors[ImGuiCol_CheckMark] = accent;
    style.Colors[ImGuiCol_SliderGrab] = accent;
    style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(1.f, 1.f, 1.f, 1.f);
    style.Colors[ImGuiCol_Header] = ImVec4(accent.x, accent.y, accent.z, 0.22f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(accent.x, accent.y, accent.z, 0.42f);
    style.Colors[ImGuiCol_HeaderActive] = ImVec4(accent.x, accent.y, accent.z, 0.60f);
    style.Colors[ImGuiCol_Border] = ImVec4(accent.x, accent.y, accent.z, borderPulse);
    style.Colors[ImGuiCol_Separator] = ImVec4(accent.x, accent.y, accent.z, 0.28f);
    style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.f, 0.f, 0.f, 0.18f);
    style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(accent.x, accent.y, accent.z, 0.45f);
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = accent;
    style.Colors[ImGuiCol_ScrollbarGrabActive] = accent;
    style.Colors[ImGuiCol_Text] = ImVec4(0.95f, 0.96f, 0.99f, 1.f);
    style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.56f, 0.60f, 0.68f, 1.f);
    style.Colors[ImGuiCol_TableHeaderBg] = ImVec4(accent.x, accent.y, accent.z, 0.16f);
    style.Colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.f, 1.f, 1.f, 0.025f);
}

static ImFont* SelectedFont()
{
    const int index = (Config::font_index < 0 || Config::font_index >= 6) ? 0 : Config::font_index;
    return gMenuFonts[index] ? gMenuFonts[index] : gMenuFonts[0];
}

static void ApplyMacePulse(ImGuiStyle& style)
{
    const float phase = fmodf(static_cast<float>(ImGui::GetTime()) * 1.2f, 3.f);
    const ImVec4 white(0.96f, 0.96f, 1.0f, 1.0f);
    const ImVec4 purple(0.55f, 0.12f, 0.95f, 1.0f);
    const ImVec4 black(0.08f, 0.04f, 0.14f, 1.0f);
    const ImVec4 pulse = Cycle3Colors(white, purple, black, phase);
    style.Colors[ImGuiCol_CheckMark] = pulse;
    style.Colors[ImGuiCol_SliderGrab] = purple;
    style.Colors[ImGuiCol_Border] = ImVec4(pulse.x, pulse.y, pulse.z, 0.65f);
}

static void ApplyRainbowOverride(ImGuiStyle& style)
{
    const float hue = fmodf(static_cast<float>(ImGui::GetTime()) * 0.35f, 1.f);
    const ImVec4 rainbow = ImColor::HSV(hue, 0.85f, 0.98f);
    style.Colors[ImGuiCol_CheckMark] = rainbow;
    style.Colors[ImGuiCol_SliderGrab] = rainbow;
    style.Colors[ImGuiCol_Border] = ImVec4(rainbow.x, rainbow.y, rainbow.z, 0.65f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(rainbow.x * 0.78f, rainbow.y * 0.78f, rainbow.z * 0.78f, 1.f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(rainbow.x, rainbow.y, rainbow.z, 0.45f);
}

static void ModuleHelp(const char* description)
{
    ImGui::SameLine();
    ImGui::TextDisabled("[?]");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::BeginTooltip();
        ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_CheckMark], "Module Info");
        ImGui::Separator();
        ImGui::TextWrapped("%s", description);
        ImGui::EndTooltip();
    }
}

// Smooth animated pill toggle switch
static bool ToggleSwitch(const char* label, bool* value, const char* help = nullptr)
{
    ImGui::PushID(label);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float height = ImGui::GetFrameHeight() * 0.78f;
    const float width = height * 1.85f;
    const float radius = height * 0.5f;
    const float textYOffset = (ImGui::GetFrameHeight() - ImGui::GetTextLineHeight()) * 0.5f;
    const float switchYOffset = (ImGui::GetFrameHeight() - height) * 0.5f;

    const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    const float totalW = (std::max)(width + (labelSize.x > 0.f ? (10.f + labelSize.x) : 0.f), 1.f);

    ImGui::InvisibleButton("##toggle", ImVec2(totalW, ImGui::GetFrameHeight()));
    const bool clicked = ImGui::IsItemClicked();
    if (clicked)
        *value = !*value;
    const bool hovered = ImGui::IsItemHovered();

    static std::unordered_map<ImGuiID, float> animState;
    const ImGuiID id = ImGui::GetItemID();
    float& t = animState[id];
    const float target = *value ? 1.f : 0.f;
    const float speed = ImGui::GetIO().DeltaTime * 12.f;
    t += (target - t) * (std::min)(1.f, speed);

    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    const ImVec4 offBg(1.f, 1.f, 1.f, hovered ? 0.18f : 0.11f);
    const ImVec4 onBg(accent.x, accent.y, accent.z, hovered ? 1.0f : 0.88f);
    const ImVec4 trackCol = LerpColor(offBg, onBg, t);

    const ImVec2 s0(p.x, p.y + switchYOffset);
    const ImVec2 s1(p.x + width, p.y + switchYOffset + height);
    draw->AddRectFilled(s0, s1, ImGui::ColorConvertFloat4ToU32(trackCol), radius);
    if (*value)
        draw->AddRect(s0, s1, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.55f)), radius, 0, 1.f);

    const float knobX = s0.x + radius + t * (width - radius * 2.f);
    const float knobY = s0.y + radius;
    draw->AddCircleFilled(ImVec2(knobX, knobY), radius - 2.5f, IM_COL32(248, 250, 255, 255), 16);

    if (labelSize.x > 0.f)
    {
        const ImU32 textCol = *value
            ? IM_COL32(245, 247, 255, 255)
            : ImGui::ColorConvertFloat4ToU32(ImVec4(0.76f, 0.80f, 0.88f, 1.f));
        draw->AddText(ImVec2(p.x + width + 10.f, p.y + textYOffset), textCol, label);
    }

    ImGui::PopID();
    if (help)
        ModuleHelp(help);
    return clicked;
}

static void DrawHitmarkerSoundControls()
{
    ToggleSwitch("Hitmarker sound (local)", &Config::hitmarker_sound, "Plays a local sound or custom audio file on hit.");
    if (ImGui::Button("Choose audio file", ImVec2(-1.f, 0.f)))
        ChooseHitmarkerSound();
    if (Config::hitmarker_sound_path[0])
        ImGui::TextWrapped("File: %s", Config::hitmarker_sound_path);
    if (Config::hitmarker_sound && Config::hitmarker_sound_path[0])
        ImGui::SliderInt("Sound length", &Config::hitmarker_sound_duration_ms, 10, 2000, "%d ms");
}

static void ApplyGlockWithSwitch()
{
    Config::fast_firerate = true;
    Config::Values::firerate = 24.f;
    Config::disable_recoil = true;
    Config::full_auto = true;
    Toasts::Push(Toasts::Type::Accent, "Preset Applied", "Glock with Switch enabled.");
}

static void DisconnectFromServer()
{
    if (Globals::Hax::oNetworkManagerInstance && Globals::Hax::oDisconnectClient)
    {
        Multiplayer_NetworkManager_o* manager = Globals::Hax::oNetworkManagerInstance(nullptr);
        if (manager)
            Globals::Hax::oDisconnectClient(manager, nullptr);
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        Globals::Hax::playerList.clear();
        Globals::Hax::playerSnapshots.clear();
        Globals::Hax::localPlayer = nullptr;
        Toasts::Push(Toasts::Type::Info, "Disconnected", "Left the current server.");
    }
}

static void SaveMenuConfig()
{
    std::ofstream file("hpMenu_config.ini", std::ios::trunc);
    if (file)
    {
        for (bool* option : Config::conf)
            file << (*option ? 1 : 0) << '\n';
        Toasts::Push(Toasts::Type::Success, "Config Saved", "Saved settings to hpMenu_config.ini");
    }
}

static void LoadMenuConfig()
{
    std::ifstream file("hpMenu_config.ini");
    int value = 0;
    bool loadedAny = false;
    for (bool* option : Config::conf)
    {
        if (!(file >> value))
            break;
        *option = value != 0;
        loadedAny = true;
    }
    if (loadedAny)
        Toasts::Push(Toasts::Type::Success, "Config Loaded", "Loaded settings from hpMenu_config.ini");
    else
        Toasts::Push(Toasts::Type::Warning, "Config Missing", "No hpMenu_config.ini found.");
}

void InitGui()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags = ImGuiConfigFlags_NoMouseCursorChange;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    gMenuFonts[0] = io.Fonts->AddFontDefault();
    const char* fontPaths[] = {
        "C:\\Windows\\Fonts\\arial.ttf",
        "C:\\Windows\\Fonts\\consola.ttf",
        "C:\\Windows\\Fonts\\cour.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\tahoma.ttf"
    };
    for (int i = 1; i < 6; ++i)
        gMenuFonts[i] = io.Fonts->AddFontFromFileTTF(fontPaths[i - 1], 16.f);

    ImGui_ImplWin32_Init(Globals::Gui::window);
    ImGui_ImplDX11_Init(Globals::Gui::pDevice, Globals::Gui::pContext);

    ApplyTheme(ImGui::GetStyle(), Config::theme_index);
    Globals::Gui::windowFlags &= ~ImGuiWindowFlags_NoMove;

    if (Config::startup_screen)
        Startup::Trigger();
    else if (Config::startup_sound)
        Startup::PlayStartupSound();
}

bool init = false;
bool render = true;

LRESULT __stdcall WndProc(const HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_KEYDOWN && !(lParam & (1LL << 30)))
    {
        if (GetForegroundWindow() == hWnd && static_cast<int>(wParam) == Config::menu_key)
        {
            render = !render;
            Globals::Gui::menuOpen.store(render, std::memory_order_release);
            return true;
        }
        if (GetForegroundWindow() == hWnd && static_cast<int>(wParam) == Config::panic_key)
        {
            DisableAllModules();
            Toasts::Push(Toasts::Type::Warning, "Panic Key", "All modules disabled.");
            return true;
        }
    }

    if (render && ImGui::GetCurrentContext() &&
        ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam))
        return true;

    return CallWindowProc(Globals::Gui::oWndProc, hWnd, uMsg, wParam, lParam);
}

static void DrawHudOverlays()
{
    const ImGuiIO& io = ImGui::GetIO();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    if (!draw)
        return;

    // Custom crosshair
    if (Config::custom_crosshair)
    {
        const ImVec2 c(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
        const float sz = Config::Values::crosshair_size;
        const float gap = Config::Values::crosshair_gap;
        const ImU32 accentCol = ImGui::ColorConvertFloat4ToU32(style.Colors[ImGuiCol_CheckMark]);
        const ImU32 outCol = IM_COL32(0, 0, 0, 210);
        auto drawArm = [&](ImVec2 a, ImVec2 b) {
            draw->AddLine(a, b, outCol, 3.5f);
            draw->AddLine(a, b, accentCol, 1.6f);
        };
        drawArm(ImVec2(c.x - gap - sz, c.y), ImVec2(c.x - gap, c.y));
        drawArm(ImVec2(c.x + gap, c.y), ImVec2(c.x + gap + sz, c.y));
        drawArm(ImVec2(c.x, c.y - gap - sz), ImVec2(c.x, c.y - gap));
        drawArm(ImVec2(c.x, c.y + gap), ImVec2(c.x, c.y + gap + sz));
        draw->AddCircleFilled(c, 1.8f, accentCol);
    }

    // Triggerbot / Aim FOV circle
    if (Config::show_fov_circle)
    {
        const ImVec2 c(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
        const ImVec4 ac = style.Colors[ImGuiCol_CheckMark];
        draw->AddCircle(c, Config::Values::trigger_radius_px, ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, 0.45f)), 48, 1.4f);
    }

    // Hitmarker cross
    if (Config::hitmarkers && GetTickCount64() < Globals::Hax::hitmarkerUntil.load(std::memory_order_acquire))
    {
        const ImVec2 center(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
        const ImU32 color = IM_COL32(255, 255, 255, 240);
        draw->AddLine(ImVec2(center.x - 12.f, center.y - 12.f), ImVec2(center.x - 4.f, center.y - 4.f), color, 2.f);
        draw->AddLine(ImVec2(center.x + 12.f, center.y - 12.f), ImVec2(center.x + 4.f, center.y - 4.f), color, 2.f);
        draw->AddLine(ImVec2(center.x - 12.f, center.y + 12.f), ImVec2(center.x - 4.f, center.y + 4.f), color, 2.f);
        draw->AddLine(ImVec2(center.x + 12.f, center.y + 12.f), ImVec2(center.x + 4.f, center.y + 4.f), color, 2.f);
    }

    if ((Config::player_esp || Config::esp_tracers) &&
        Globals::Net::isConnected.load(std::memory_order_relaxed))
    {
        std::vector<Globals::PlayerSnapshot> snapshots;
        {
            std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
            snapshots = Globals::Hax::playerSnapshots;
        }

        const ImU32 boxColor = ImGui::ColorConvertFloat4ToU32(style.Colors[ImGuiCol_CheckMark]);
        const ImU32 textColor = IM_COL32(245, 248, 255, 240);
        const ImVec2 screenSize = io.DisplaySize;
        for (const auto& player : snapshots)
        {
            if (player.isLocal || player.isDead || !player.hasPosition)
                continue;

            Vector3 feet{};
            Vector3 headWorld = player.position;
            headWorld.y += 1.8f;
            Vector3 head{};
            if (!WorldToScreenSafe(player.position, feet) || !WorldToScreenSafe(headWorld, head))
                continue;

            const ImVec2 foot2d(feet.x, screenSize.y - feet.y);
            const ImVec2 head2d(head.x, screenSize.y - head.y);
            if (foot2d.x < -100.f || foot2d.x > screenSize.x + 100.f ||
                foot2d.y < -100.f || foot2d.y > screenSize.y + 100.f)
                continue;

            if (Config::esp_tracers)
                draw->AddLine(ImVec2(screenSize.x * 0.5f, screenSize.y), foot2d,
                    ImGui::ColorConvertFloat4ToU32(ImVec4(0.35f, 0.80f, 1.0f, 0.70f)), 1.2f);

            if (!Config::player_esp)
                continue;

            const float height = fmaxf(18.f, fabsf(foot2d.y - head2d.y));
            const float width = height * 0.42f;
            const ImVec2 top(head2d.x - width * 0.5f, head2d.y);
            const ImVec2 bottom(head2d.x + width * 0.5f, foot2d.y);
            draw->AddRect(top, bottom, boxColor, 0.f, 0, 1.3f);

            char label[128]{};
            std::snprintf(label, sizeof(label), "[%u] %s%s", static_cast<unsigned>(player.id),
                player.name[0] ? player.name : "Player", player.health > 0 ? "" : "");
            const ImVec2 labelSize = ImGui::CalcTextSize(label);
            draw->AddText(ImVec2(head2d.x - labelSize.x * 0.5f, top.y - labelSize.y - 2.f), textColor, label);
            if (player.health > 0)
            {
                char health[32]{};
                std::snprintf(health, sizeof(health), "%d HP", player.health);
                const ImVec2 healthSize = ImGui::CalcTextSize(health);
                draw->AddText(ImVec2(head2d.x - healthSize.x * 0.5f, bottom.y + 2.f), IM_COL32(130, 255, 150, 230), health);
            }
        }
    }

    if (!Config::performance_overlay && !Config::net_overlay)
        return;

    const bool connected = Globals::Net::isConnected.load(std::memory_order_relaxed);
    const int32_t ping = Globals::Net::pingMs.load(std::memory_order_relaxed);
    const bool desynced = Globals::Net::isDesynced.load(std::memory_order_relaxed);

    char hudText[160]{};
    const char* menuLabel = Config::theme_index == kJeskoTheme ? "JESKO MENU" : "hpsInternalMenu";
    if (connected)
    {
        std::snprintf(hudText, sizeof(hudText), "%s  |  %.0f FPS  |  %d ms%s", menuLabel,
            io.Framerate,
            ping >= 0 ? ping : 0,
            desynced ? "  |  DESYNC" : "");
    }
    else
    {
        std::snprintf(hudText, sizeof(hudText), "%s  |  %.0f FPS  |  Offline", menuLabel, io.Framerate);
    }

    const ImVec2 textSize = ImGui::CalcTextSize(hudText);
    const float x0 = 14.f;
    const float y0 = 14.f;
    const float x1 = x0 + textSize.x + 22.f;
    const float y1 = y0 + textSize.y + 12.f;

    const ImVec4 bg = style.Colors[ImGuiCol_WindowBg];
    const ImVec4 accent = desynced
        ? ImVec4(0.96f, 0.28f, 0.32f, 1.f)
        : style.Colors[ImGuiCol_CheckMark];

    draw->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), ImGui::ColorConvertFloat4ToU32(ImVec4(bg.x, bg.y, bg.z, 0.86f)), 7.f);
    draw->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.50f)), 7.f, 0, 1.2f);
    draw->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + 3.5f, y1), ImGui::ColorConvertFloat4ToU32(accent), 7.f, ImDrawFlags_RoundCornersLeft);
    draw->AddText(ImVec2(x0 + 12.f, y0 + 6.f), IM_COL32(242, 245, 255, 245), hudText);
}

static void DrawKoenigseggBadge()
{
    // A self-contained wordmark-style badge keeps the easter egg available even
    // when the external game assets or menu textures are unavailable.
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    if (!draw)
        return;

    const bool jesko = Config::theme_index == kJeskoTheme;
    if (!jesko)
        return;
    const bool carbon = Config::theme_index == kNakedCarbonTheme;
    const ImVec4 red = ImVec4(0.95f, 0.05f, 0.08f, 1.f);
    const ImVec4 silver = ImVec4(0.82f, 0.86f, 0.92f, 1.f);
    const ImVec4 accent = jesko ? LerpColor(red, ImVec4(1.f, 0.35f, 0.08f, 1.f),
        0.5f + 0.5f * sinf(static_cast<float>(ImGui::GetTime()) * 4.f)) : silver;
    const ImU32 accentCol = ImGui::ColorConvertFloat4ToU32(accent);
    const float width = jesko ? 174.f : 158.f;
    const float height = 40.f;
    const ImVec2 badgeMin(io.DisplaySize.x - width - 16.f, 14.f);
    const ImVec2 badgeMax(badgeMin.x + width, badgeMin.y + height);

    draw->AddRectFilled(badgeMin, badgeMax, IM_COL32(8, 10, 14, 220), 8.f);
    draw->AddRect(badgeMin, badgeMax, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.78f)), 8.f, 0, 1.4f);
    if (void* logo = Startup::GetKoenigseggLogo())
    {
        draw->AddImage(reinterpret_cast<ImTextureID>(logo),
            ImVec2(badgeMin.x + 7.f, badgeMin.y + 5.f), ImVec2(badgeMin.x + 33.f, badgeMin.y + 35.f),
            ImVec2(0.315f, 0.044f), ImVec2(0.685f, 0.956f), IM_COL32(255, 255, 255, 245));
    }
    else
    {
        draw->AddCircle(ImVec2(badgeMin.x + 20.f, badgeMin.y + 20.f), 12.f, accentCol, 24, 1.5f);
        draw->AddText(ImVec2(badgeMin.x + 14.f, badgeMin.y + 11.f), accentCol, "K");
    }
    draw->AddText(ImVec2(badgeMin.x + 39.f, badgeMin.y + 7.f), IM_COL32(242, 245, 250, 245), "KOENIGSEGG");
    draw->AddText(ImVec2(badgeMin.x + 40.f, badgeMin.y + 23.f), accentCol, jesko ? "JESKO MENU" : (carbon ? "NAKED CARBON" : "AUTOMOTIVE EASTER EGG"));
}

static void DrawCastingOverlay()
{
    if (!Config::casting_mode)
        return;

    std::vector<Globals::PlayerSnapshot> players;
    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        for (const auto& snapshot : Globals::Hax::playerSnapshots)
            if (!snapshot.isLocal && !snapshot.isDead)
                players.push_back(snapshot);
    }

    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, 12.f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
    ImGui::Begin("Casting##PlayerIds", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);
    ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_CheckMark], "CASTING");
    ImGui::SameLine();
    ImGui::TextDisabled("[ / ] switch target");
    ImGui::Separator();
    if (players.empty())
    {
        ImGui::TextDisabled("No live players");
    }
    else
    {
        for (const auto& player : players)
        {
            const bool active = static_cast<int>(player.id) == Config::casting_target_id;
            if (active)
                ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_CheckMark], "[%u] %s",
                    static_cast<unsigned>(player.id), player.name[0] ? player.name : "Unknown");
            else
                ImGui::Text("[%u] %s", static_cast<unsigned>(player.id), player.name[0] ? player.name : "Unknown");
            ImGui::SameLine();
        }
    }
    ImGui::End();
}

static bool gBananaEasterEgg = false;
static ULONGLONG gBananaEasterEggUntil = 0;
static bool gJeskoEasterEgg = false;
static int gThemeBeforeJesko = 0;

static void PollEasterEggs()
{
    static constexpr int kKonami[] = {
        VK_UP, VK_UP, VK_DOWN, VK_DOWN, VK_LEFT,
        VK_RIGHT, VK_LEFT, VK_RIGHT
    };
    static size_t progress = 0;
    static ULONGLONG lastInputMs = 0;

    const ULONGLONG now = GetTickCount64();
    static ULONGLONG f6WindowStart = 0;
    static int f6Presses = 0;
    if (GetAsyncKeyState(VK_F6) & 1)
    {
        if (f6WindowStart == 0 || now - f6WindowStart > 1400)
        {
            f6WindowStart = now;
            f6Presses = 0;
        }
        ++f6Presses;
        if (f6Presses >= 3)
        {
            f6Presses = 0;
            f6WindowStart = 0;
            gJeskoEasterEgg = !gJeskoEasterEgg;
            if (gJeskoEasterEgg)
            {
                gThemeBeforeJesko = Config::theme_index == kJeskoTheme ? 0 : Config::theme_index;
                Config::theme_index = kJeskoTheme;
            }
            else if (Config::theme_index == kJeskoTheme)
            {
                Config::theme_index = gThemeBeforeJesko;
            }
            Toasts::Push(gJeskoEasterEgg ? Toasts::Type::Success : Toasts::Type::Info,
                "JESKO MENU",
                gJeskoEasterEgg ? "Unlocked — redline pulse enabled." : "Locked.",
                3.0f);
        }
    }

    if (GetAsyncKeyState(VK_F8) & 1)
    {
        gBananaEasterEgg = !gBananaEasterEgg;
        Config::banana_mode = gBananaEasterEgg;
        gBananaEasterEggUntil = gBananaEasterEgg ? now + 8000 : 0;
        Toasts::Push(
            gBananaEasterEgg ? Toasts::Type::Success : Toasts::Type::Info,
            "???",
            gBananaEasterEgg ? "the banana knows." : "the banana sleeps.",
            2.5f);
    }

    if (now - lastInputMs > 2500)
        progress = 0;

    for (int key : kKonami)
    {
        if ((GetAsyncKeyState(key) & 1) == 0)
            continue;

        lastInputMs = now;
        if (key == kKonami[progress])
            ++progress;
        else
            progress = key == kKonami[0] ? 1 : 0;

        if (progress == ARRAYSIZE(kKonami))
        {
            progress = 0;
            gBananaEasterEgg = true;
            Config::banana_mode = true;
            gBananaEasterEggUntil = now + 10000;
            Toasts::Push(Toasts::Type::Success, "BANANA PROTOCOL", "Arrow sequence accepted.", 4.0f);
        }
        break;
    }

    if (gBananaEasterEgg && gBananaEasterEggUntil != 0 && now >= gBananaEasterEggUntil)
    {
        gBananaEasterEgg = false;
        Config::banana_mode = false;
    }
}

static void DrawEasterEggOverlay()
{
    if (!gBananaEasterEgg)
        return;

    ImGui::SetNextWindowPos(ImVec2(18.f, 18.f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.82f);
    if (ImGui::Begin("BananaEgg##HPs", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs))
    {
        ImGui::TextColored(ImVec4(1.f, 0.82f, 0.12f, 1.f), "BANANA MODE");
        ImGui::TextDisabled("The banana knows.");
    }
    ImGui::End();
}

HRESULT __stdcall hkPresent(IDXGISwapChain* pSwapChain, UINT SyncInterval, UINT Flags)
{
    Globals::Gui::presentActive.store(true, std::memory_order_release);

    if (!init)
    {
        if (SUCCEEDED(pSwapChain->GetDevice(__uuidof(ID3D11Device), (void**)&Globals::Gui::pDevice)))
        {
            Globals::Gui::pDevice->GetImmediateContext(&Globals::Gui::pContext);
            DXGI_SWAP_CHAIN_DESC sd;
            pSwapChain->GetDesc(&sd);
            Globals::Gui::window = sd.OutputWindow;
            ID3D11Texture2D* pBackBuffer;
            pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (LPVOID*)&pBackBuffer);
            Globals::Gui::pDevice->CreateRenderTargetView(pBackBuffer, NULL, &Globals::Gui::mainRenderTargetView);
            pBackBuffer->Release();
            Globals::Gui::oWndProc = (WNDPROC)SetWindowLongPtr(Globals::Gui::window, GWLP_WNDPROC, (LONG_PTR)WndProc);
            InitGui();
            init = true;
        }
        else
        {
            Globals::Gui::presentActive.store(false, std::memory_order_release);
            return Globals::Gui::oPresent(pSwapChain, SyncInterval, Flags);
        }
    }

    PollNetworkAndPlayers();
    PollFireModeSwitchFromInput();
    PollClickTeleport();
    ApplyCastingCamera();
    PollEasterEggs();

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ApplyTheme(ImGui::GetStyle(), Config::theme_index);
    if (Config::monkey_mode || Config::extra_rainbow_ui || Config::banana_mode)
        ApplyRainbowOverride(ImGui::GetStyle());
    if (Config::mace_mode)
        ApplyMacePulse(ImGui::GetStyle());

    ImGui::PushFont(SelectedFont());
    Menu(render);
    Minimap::Render();
    Minimap::RenderESP();
    DrawHudOverlays();
    DrawKoenigseggBadge();
    DrawCastingOverlay();
    Startup::Render();
    Toasts::Render();
    ImGui::PopFont();

    ImGui::Render();

    Globals::Gui::pContext->OMSetRenderTargets(1, &Globals::Gui::mainRenderTargetView, NULL);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    Globals::Gui::presentActive.store(false, std::memory_order_release);
    return Globals::Gui::oPresent(pSwapChain, SyncInterval, Flags);
}

template <typename DrawFn>
static void SectionCard(const char* id, const char* title, float height, DrawFn drawFn)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::BeginChild(id, ImVec2(0.f, height), true);
    const ImVec2 p = ImGui::GetWindowPos();
    const float w = ImGui::GetWindowWidth();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    draw->AddRectFilled(
        ImVec2(p.x + 12.f, p.y),
        ImVec2(p.x + w - 12.f, p.y + 2.5f),
        ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.70f)),
        2.f);
    ImGui::TextColored(accent, "%s", title);
    ImGui::Separator();
    drawFn();
    ImGui::EndChild();
}

static void DrawPlayersTable()
{
    std::vector<Globals::PlayerSnapshot> snapshots;
    Vector3 localPos{};
    bool hasLocalPos = false;
    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        snapshots = Globals::Hax::playerSnapshots;
    }
    for (const auto& s : snapshots)
    {
        if (s.isLocal && s.hasPosition)
        {
            localPos = s.position;
            hasLocalPos = true;
            break;
        }
    }

    ImGui::Text("Tracked players: %zu", snapshots.size());
    if (ImGui::BeginTable("PlayersTable", 5, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 42.f);
        ImGui::TableSetupColumn("Player");
        ImGui::TableSetupColumn("HP", ImGuiTableColumnFlags_WidthFixed, 56.f);
        ImGui::TableSetupColumn("K / D", ImGuiTableColumnFlags_WidthFixed, 64.f);
        ImGui::TableSetupColumn("Dist", ImGuiTableColumnFlags_WidthFixed, 68.f);
        ImGui::TableHeadersRow();

        for (const auto& s : snapshots)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%u", static_cast<unsigned>(s.id));

            ImGui::TableNextColumn();
            if (s.isLocal)
                ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_CheckMark], "%s (You)", s.name[0] ? s.name : "Local");
            else if (s.isDead)
                ImGui::TextDisabled("%s [DEAD]", s.name[0] ? s.name : "Unknown");
            else
                ImGui::Text("%s", s.name[0] ? s.name : "Unknown");

            ImGui::TableNextColumn();
            ImGui::Text("%d", s.health);

            ImGui::TableNextColumn();
            ImGui::Text("%u / %u", static_cast<unsigned>(s.kills), static_cast<unsigned>(s.deaths));

            ImGui::TableNextColumn();
            if (s.isLocal)
                ImGui::TextDisabled("-");
            else if (hasLocalPos && s.hasPosition)
            {
                const float dx = s.position.x - localPos.x;
                const float dy = s.position.y - localPos.y;
                const float dz = s.position.z - localPos.z;
                const float dist = sqrtf(dx * dx + dy * dy + dz * dz);
                ImGui::Text("%.0fm", dist);
            }
            else
                ImGui::TextDisabled("?");
        }
        ImGui::EndTable();
    }
}

void Menu(bool renderMenu)
{
    static int selectedTab = 0;
    static bool lastLowGraphics = false;
    static char moduleSearch[64] = {};
    static float menuProgress = 1.f;

    if (Config::mace_mode)
        Config::super_speed = false;

    if (Config::low_graphics != lastLowGraphics)
    {
        if (Globals::Hax::oSetMasterTextureLimit) Globals::Hax::oSetMasterTextureLimit(Config::low_graphics ? 2 : 0, nullptr);
        if (Globals::Hax::oSetSoftParticles) Globals::Hax::oSetSoftParticles(!Config::low_graphics, nullptr);
        if (Globals::Hax::oSetVSyncCount) Globals::Hax::oSetVSyncCount(Config::low_graphics ? 0 : 1, nullptr);
        if (Globals::Hax::oSetAntiAliasing) Globals::Hax::oSetAntiAliasing(Config::low_graphics ? 0 : 2, nullptr);
        lastLowGraphics = Config::low_graphics;
    }

    if (!renderMenu)
    {
        menuProgress = 0.f;
        return;
    }

    if (Config::menu_animations)
        menuProgress = fminf(1.f, menuProgress + ImGui::GetIO().DeltaTime * Config::Values::menu_anim_speed);
    else
        menuProgress = 1.f;

    ImGui::GetStyle().Alpha = Config::Values::menu_opacity * menuProgress;

    if (Config::compact_clickgui)
    {
        auto panel = [](const char* title, const ImVec2& firstPosition, auto drawContent)
        {
            ImGui::SetNextWindowPos(firstPosition, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSizeConstraints(ImVec2(205.f, 90.f), ImVec2(520.f, 640.f));
            ImGui::Begin(title, nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            drawContent();
            ImGui::End();
        };

        panel("hpsInternalMenu", ImVec2(14.f, 60.f), [] {
            ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_CheckMark], "hpsInternalMenu v117");
            ImGui::TextDisabled("ClickGUI Mode");
            if (ImGui::Button("Switch to Remastered UI", ImVec2(-1.f, 0.f)))
                Config::compact_clickgui = false;
            if (ImGui::Button("Disable All", ImVec2(-1.f, 0.f)))
                DisableAllModules();
            if (ImGui::Button("Disconnect", ImVec2(-1.f, 0.f)))
                DisconnectFromServer();
            ImGui::Separator();
            size_t count = 0;
            for (bool* option : Config::conf) if (*option) ++count;
            ImGui::Text("Active modules: %zu", count);
            ImGui::Text("Ping: %d ms", Globals::Net::pingMs.load(std::memory_order_relaxed));
        });

        panel("Combat", ImVec2(240.f, 60.f), [] {
            ToggleSwitch("Aim assist", &Config::aim_assist);
            if (Config::aim_assist)
            {
                ImGui::SliderFloat("Aim range", &Config::Values::aim_range, 10.f, 250.f, "%.0f m");
                ImGui::SliderFloat("Aim strength", &Config::Values::aim_strength, 0.05f, 1.0f, "%.2f");
            }
            ToggleSwitch("Auto shoot", &Config::auto_shoot);
            ToggleSwitch("Triggerbot", &Config::triggerbot);
            if (Config::triggerbot)
                ImGui::SliderFloat("Trigger radius", &Config::Values::trigger_radius_px, 8.f, 90.f, "%.0f px");
            ToggleSwitch("Fast firerate", &Config::fast_firerate);
            ImGui::Combo("Preset", &Config::fire_rate_preset, kFireRatePresetNames, IM_ARRAYSIZE(kFireRatePresetNames));
            if (ImGui::IsItemEdited()) ApplyFireRatePreset(Config::fire_rate_preset);
            if (Config::fast_firerate)
                ImGui::SliderFloat("Fire rate", &Config::Values::firerate, 1.f, 100.f);
            ToggleSwitch("No reload", &Config::instant_reload);
            ToggleSwitch("Semi-auto", &Config::semi_auto);
            ToggleSwitch("No recoil", &Config::disable_recoil);
            ToggleSwitch("No spread", &Config::no_spread);
            ToggleSwitch("No weapon bob", &Config::no_weapon_bob);
            ToggleSwitch("Full auto", &Config::full_auto);
            ToggleSwitch("AP bullets", &Config::armor_piercing);
            ToggleSwitch("Fast bullets", &Config::fast_bullets);
            if (Config::fast_bullets)
                ImGui::SliderFloat("Speed mult", &Config::Values::bullet_speed_mult, 1.f, 5.f, "%.1fx");
            ToggleSwitch("Damage boost [CS]", &Config::damage_boost);
            if (Config::damage_boost)
                ImGui::SliderFloat("Dmg mult", &Config::Values::damage_mult, 1.f, 5.f, "%.1fx");
            ToggleSwitch("Multi-bullet", &Config::multi_bullet);
            if (Config::multi_bullet)
                ImGui::SliderInt("Bullets/shot", &Config::Values::bullet_count, 1, 12);
            ToggleSwitch("Explosive bullets [CS]", &Config::explosive_bullets);
            if (ImGui::Button("Glock with Switch", ImVec2(-1.f, 0.f)))
                ApplyGlockWithSwitch();
        });

        panel("Movement & World", ImVec2(475.f, 60.f), [] {
            ToggleSwitch("Super speed", &Config::super_speed);
            if (Config::super_speed)
            {
                ImGui::SliderFloat("Move speed", &Config::Values::movespeed, 4500.f, 15000.f);
                ImGui::SliderFloat("Air speed", &Config::Values::speedfactor, 1.f, 10.f);
            }
            ToggleSwitch("ClickTP", &Config::click_tp, "Right-click to teleport to the surface under your crosshair.");
            ToggleSwitch("Frog mode", &Config::frog_mode);
            ToggleSwitch("Space bullets", &Config::space_bullets);
            ToggleSwitch("FOV adjust", &Config::fov_adjust);
            if (Config::fov_adjust)
                ImGui::SliderFloat("FOV", &Config::Values::fov, 60.f, 160.f, "%.0f");
            ToggleSwitch("X-Ray", &Config::wallhackz, "Shows player outlines through geometry.");
            ToggleSwitch("Fullbright", &Config::fullbright);
            ToggleSwitch("Low graphics", &Config::low_graphics);
        });

        panel("Fun & Extras", ImVec2(710.f, 60.f), [] {
            ToggleSwitch("Monkey mode", &Config::monkey_mode);
            ToggleSwitch("Rainbow menu", &Config::extra_rainbow_ui);
            ToggleSwitch("Mace mode [CS]", &Config::mace_mode);
            ToggleSwitch("Cat mode [Exp]", &Config::cat_mode);
            if (Config::cat_mode)
                ImGui::SliderFloat("Meow sec", &Config::Values::cat_interval, 1.f, 60.f, "%.0f s");
            ToggleSwitch("Cat auto play [Exp]", &Config::cat_auto_play);
            if (Config::cat_auto_play)
                ImGui::SliderFloat("Cat rate", &Config::Values::cat_fire_rate, 1.f, 24.f, "%.0f");
            ToggleSwitch("Swearing bypass", &Config::swear_bypass);
            ToggleSwitch("School shooter", &Config::school_shooter);
            ToggleSwitch("No damage", &Config::no_damage);
            ToggleSwitch("Auto respawn", &Config::auto_respawn);
            ToggleSwitch("Dictatorship [Exp]", &Config::dictatorship);
        });

        panel("HUD & Toasts", ImVec2(14.f, 360.f), [] {
            ToggleSwitch("Net / Ping pill", &Config::net_overlay);
            ToggleSwitch("Hitmarkers [CS]", &Config::hitmarkers);
            DrawHitmarkerSoundControls();
            ToggleSwitch("Minimap", &Config::minimap);
            if (Config::minimap)
            {
                ImGui::SliderFloat("Map range", &Config::Values::minimap_range, 10.f, 500.f, "%.0f m");
                ImGui::SliderFloat("Map size", &Config::Values::minimap_size, 120.f, 320.f, "%.0f px");
            }
            ImGui::Separator();
            ToggleSwitch("Enable toasts", &Config::toasts_enabled);
            ToggleSwitch("Toast sound", &Config::toast_sound);
            ToggleSwitch("Join/Leave toasts", &Config::toast_player_events);
            ToggleSwitch("Ping/Desync toasts", &Config::toast_network_events);
        });

        panel("Settings", ImVec2(270.f, 360.f), [] {
            ImGui::Combo("Theme", &Config::theme_index, kThemeNames, IM_ARRAYSIZE(kThemeNames));
            if (IsPulsingTheme(Config::theme_index))
                ImGui::SliderFloat("Pulse speed", &Config::Values::theme_pulse_speed, 0.3f, 4.0f, "%.1fx");
            ImGui::Combo("Font", &Config::font_index, kFontNames, IM_ARRAYSIZE(kFontNames));
            ImGui::SliderFloat("Opacity", &Config::Values::menu_opacity, 0.65f, 1.0f, "%.2f");
            ToggleSwitch("Startup screen", &Config::startup_screen);
            ToggleSwitch("Startup sound", &Config::startup_sound);
            if (ImGui::Button("Replay Startup", ImVec2(-1.f, 0.f)))
                Startup::Trigger();
            if (ImGui::Button("Save config", ImVec2(-1.f, 0.f)))
                SaveMenuConfig();
            if (ImGui::Button("Load config", ImVec2(-1.f, 0.f)))
                LoadMenuConfig();
        });
        return;
    }

    // Remastered Main Menu (Sidebar + Header + Grouped Cards)
    const float slideY = (1.f - menuProgress) * -18.f;
    ImGui::SetNextWindowPos(ImVec2(70.f, 60.f + slideY), menuProgress < 1.f ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(860.f, 590.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(680.f, 460.f), ImVec2(1400.f, 960.f));

    ImGui::Begin("hpsInternalMenu v117##Remastered", &::render, Globals::Gui::windowFlags | ImGuiWindowFlags_NoTitleBar);

    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    const float availH = ImGui::GetContentRegionAvail().y;

    // Left Sidebar
    ImGui::BeginChild("Sidebar", ImVec2(190.f, availH), true);
    {
        const ImVec2 winPos = ImGui::GetWindowPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(
            ImVec2(winPos.x + 16.f, winPos.y),
            ImVec2(winPos.x + 174.f, winPos.y + 3.f),
            ImGui::ColorConvertFloat4ToU32(accent),
            2.f);

        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6.f);
        ImGui::TextColored(accent, "hpsInternalMenu");
        ImGui::TextDisabled("v117 Remastered");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const char* navLabels[] = {
            "Combat",
            "Movement",
            "Visuals",
            "Players",
            "Fun",
            "HUD & Toasts",
            "Settings"
        };

        for (int i = 0; i < 7; ++i)
        {
            const bool active = (selectedTab == i);
            const ImVec2 btnPos = ImGui::GetCursorScreenPos();
            if (active)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(accent.x, accent.y, accent.z, 0.22f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(accent.x, accent.y, accent.z, 0.30f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 1.f));
            }
            else
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.f, 1.f, 1.f, 0.06f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.79f, 0.87f, 1.f));
            }

            if (ImGui::Button(navLabels[i], ImVec2(-1.f, 32.f)))
                selectedTab = i;

            ImGui::PopStyleColor(3);

            if (active)
            {
                draw->AddRectFilled(
                    ImVec2(btnPos.x, btnPos.y + 5.f),
                    ImVec2(btnPos.x + 3.5f, btnPos.y + 27.f),
                    ImGui::ColorConvertFloat4ToU32(accent),
                    2.f);
            }
        }

        // Bottom Status & Quick Actions
        const float footerHeight = 162.f;
        const float remaining = ImGui::GetContentRegionAvail().y - footerHeight;
        if (remaining > 0.f)
            ImGui::Dummy(ImVec2(0.f, remaining));

        ImGui::Separator();
        const bool connected = Globals::Net::isConnected.load(std::memory_order_relaxed);
        const int32_t ping = Globals::Net::pingMs.load(std::memory_order_relaxed);
        const bool desynced = Globals::Net::isDesynced.load(std::memory_order_relaxed);

        size_t activeCount = 0;
        for (bool* opt : Config::conf)
            if (*opt) ++activeCount;

        ImGui::TextColored(
            connected ? ImVec4(0.24f, 0.88f, 0.48f, 1.f) : ImVec4(0.65f, 0.68f, 0.75f, 1.f),
            connected ? "ONLINE" : "OFFLINE");
        ImGui::SameLine();
        if (connected && ping >= 0)
        {
            const ImVec4 pingCol = ping >= Config::Values::ping_warn_ms
                ? ImVec4(0.98f, 0.35f, 0.35f, 1.f)
                : (ping >= 80 ? ImVec4(0.98f, 0.76f, 0.22f, 1.f) : ImVec4(0.24f, 0.88f, 0.48f, 1.f));
            ImGui::TextColored(pingCol, "| %d ms", ping);
        }
        else
        {
            ImGui::TextDisabled("| -- ms");
        }

        if (desynced)
            ImGui::TextColored(ImVec4(0.98f, 0.30f, 0.32f, 1.f), "DESYNC DETECTED");
        else
            ImGui::TextDisabled("FPS: %.0f  |  Mods: %zu", ImGui::GetIO().Framerate, activeCount);

        ImGui::Spacing();
        if (ImGui::Button("Disable All (END)", ImVec2(-1.f, 28.f)))
        {
            DisableAllModules();
            Toasts::Push(Toasts::Type::Warning, "Modules Disabled", "All active modules turned off.");
        }
        if (ImGui::Button("Disconnect", ImVec2(-1.f, 28.f)))
            DisconnectFromServer();
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // Right Main Content Area
    ImGui::BeginChild("MainContent", ImVec2(0.f, availH), false);
    {
        // Top Header Bar
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 195.f);
        ImGui::InputTextWithHint("##module_search", "Search modules...", moduleSearch, sizeof(moduleSearch));
        ImGui::SameLine();
        if (ImGui::Button("ClickGUI Panels", ImVec2(128.f, 0.f)))
            Config::compact_clickgui = true;
        ImGui::SameLine();
        if (ImGui::Button("Hide", ImVec2(-1.f, 0.f)))
            ::render = false;

        if (Config::monkey_mode || Config::mace_mode || Globals::Net::isDesynced.load(std::memory_order_relaxed))
        {
            if (Config::monkey_mode)
            {
                const float pulse = 0.55f + 0.35f * sinf(static_cast<float>(ImGui::GetTime()) * 5.f);
                ImGui::TextColored(ImVec4(1.0f, pulse, 0.20f, 1.f), "[MONKEY MODE]");
                ImGui::SameLine();
            }
            if (Config::mace_mode)
            {
                ImGui::TextColored(ImVec4(0.85f, 0.45f, 1.0f, 1.f), "[MACE MODE]");
                ImGui::SameLine();
            }
            if (Globals::Net::isDesynced.load(std::memory_order_relaxed))
                ImGui::TextColored(ImVec4(0.98f, 0.30f, 0.32f, 1.f), "[SERVER DESYNC]");
            ImGui::NewLine();
        }
        ImGui::Separator();

        ImGui::BeginChild("TabBody", ImVec2(0.f, -24.f), false);
        const bool searching = moduleSearch[0] != '\0';

        if (searching)
        {
            SectionCard("SearchResults", "Search Results", 0.f, [&]() {
                auto item = [&](const char* name, bool* ptr, const char* help = nullptr) {
                    if (ContainsCaseInsensitive(name, moduleSearch))
                        ToggleSwitch(name, ptr, help);
                };
                item("Aim assist", &Config::aim_assist);
                item("Auto shoot", &Config::auto_shoot);
                item("Triggerbot", &Config::triggerbot);
                item("Fast firerate", &Config::fast_firerate);
                item("No reload", &Config::instant_reload);
                item("Semi-auto", &Config::semi_auto);
                item("No recoil", &Config::disable_recoil);
                item("No spread", &Config::no_spread);
                item("No weapon bob", &Config::no_weapon_bob);
                item("Full auto", &Config::full_auto);
                item("AP bullets", &Config::armor_piercing);
                item("Fast bullets", &Config::fast_bullets);
                item("Damage boost [CS]", &Config::damage_boost);
                item("Multi-bullet", &Config::multi_bullet);
                item("Explosive bullets [CS]", &Config::explosive_bullets);
                item("Explosive melees", &Config::explosive_melees);
                item("Hitmarkers [CS]", &Config::hitmarkers);
                item("Super speed", &Config::super_speed);
                item("Frog mode", &Config::frog_mode);
                item("Space bullets", &Config::space_bullets);
                item("FOV adjust", &Config::fov_adjust);
                item("Wallhacks", &Config::wallhackz);
                item("Fullbright", &Config::fullbright);
                item("Low graphics", &Config::low_graphics);
                item("Monkey mode", &Config::monkey_mode);
                item("Rainbow menu", &Config::extra_rainbow_ui);
                item("Mace mode [CS]", &Config::mace_mode);
                item("Cat mode [Exp]", &Config::cat_mode);
                item("Cat auto play [Exp]", &Config::cat_auto_play);
                item("Swearing bypass", &Config::swear_bypass);
                item("School shooter", &Config::school_shooter);
                item("No damage", &Config::no_damage);
                item("Spam", &Config::spam);
                item("Auto respawn", &Config::auto_respawn);
                item("Dictatorship [Exp]", &Config::dictatorship);
                item("Minimap", &Config::minimap);
                item("Player ESP", &Config::player_esp);
                item("Snaplines / Tracers", &Config::esp_tracers);
                item("Offscreen arrows", &Config::offscreen_arrows);
                item("Custom crosshair", &Config::custom_crosshair);
                item("FOV circle", &Config::show_fov_circle);
                item("Net / Ping overlay", &Config::net_overlay);
                item("Enable toasts", &Config::toasts_enabled);
            });
        }
        else if (selectedTab == 0) // Combat
        {
            ImGui::Columns(2, nullptr, false);
            SectionCard("CombatAssist", "Targeting & Firing", 335.f, [] {
                ToggleSwitch("Aim assist", &Config::aim_assist, "Helps align attacks toward a nearby target.");
                if (Config::aim_assist)
                {
                    ImGui::SliderFloat("Aim range", &Config::Values::aim_range, 10.f, 250.f, "%.0f m");
                    ImGui::SliderFloat("Aim strength", &Config::Values::aim_strength, 0.05f, 1.0f, "%.2f");
                }
                ToggleSwitch("Auto shoot", &Config::auto_shoot, "Fires at a nearby tracked target when focused.");
                ToggleSwitch("Triggerbot", &Config::triggerbot, "Auto-fires when an enemy is inside your crosshair radius.");
                if (Config::triggerbot)
                    ImGui::SliderFloat("Trigger radius", &Config::Values::trigger_radius_px, 8.f, 90.f, "%.0f px");
                ToggleSwitch("Full auto", &Config::full_auto, "Allows holding the fire button.");
                ToggleSwitch("Semi-auto", &Config::semi_auto, "Requires a fresh trigger press per shot.");
                ToggleSwitch("Fast firerate", &Config::fast_firerate, "Raises weapon fire rate.");
                ImGui::Combo("Preset", &Config::fire_rate_preset, kFireRatePresetNames, IM_ARRAYSIZE(kFireRatePresetNames));
                if (ImGui::IsItemEdited()) ApplyFireRatePreset(Config::fire_rate_preset);
                if (Config::fast_firerate)
                    ImGui::SliderFloat("Fire rate", &Config::Values::firerate, 1.f, 100.f);
                else
                    Config::Values::firerate = 1.f;
            });

            ImGui::NextColumn();
            SectionCard("CombatWeapons", "Weapon Modifiers", 335.f, [] {
            ToggleSwitch("No reload", &Config::instant_reload, "Makes reloads effectively instant.");
                ToggleSwitch("No recoil", &Config::disable_recoil, "Reduces weapon recoil.");
                if (Config::disable_recoil)
                    ImGui::SliderFloat("Recoil scale", &Config::Values::recoil_scale, 0.f, 1.f, "%.2f");
                ToggleSwitch("No spread", &Config::no_spread, "Removes weapon bloom and spread.");
                if (!Config::no_spread)
                    ImGui::SliderFloat("Shotgun spread", &Config::Values::shotgun_spread_scale, 0.f, 2.f, "%.2f");
                ToggleSwitch("No weapon bob", &Config::no_weapon_bob, "Eliminates weapon sway and movement bobbing.");
                ToggleSwitch("AP bullets", &Config::armor_piercing, "Increases bullet penetration.");
                ToggleSwitch("Fast bullets", &Config::fast_bullets, "Multiplies projectile velocity.");
                if (Config::fast_bullets)
                    ImGui::SliderFloat("Speed mult", &Config::Values::bullet_speed_mult, 1.f, 5.f, "%.1fx");
                ToggleSwitch("Damage boost [CS]", &Config::damage_boost, "Multiplies bullet damage locally.");
                if (Config::damage_boost)
                    ImGui::SliderFloat("Damage mult", &Config::Values::damage_mult, 1.f, 5.f, "%.1fx");
                ToggleSwitch("Multi-bullet", &Config::multi_bullet, "Spawns multiple projectiles per shot.");
                if (Config::multi_bullet)
                    ImGui::SliderInt("Bullets/shot", &Config::Values::bullet_count, 1, 12);
                ToggleSwitch("Explosive bullets [CS]", &Config::explosive_bullets, "Client-side explosive bullets.");
                ToggleSwitch("Explosive melees", &Config::explosive_melees);
                ImGui::Spacing();
                if (ImGui::Button("Glock with Switch", ImVec2(-1.f, 30.f)))
                    ApplyGlockWithSwitch();
            });
            ImGui::Columns(1);
        }
        else if (selectedTab == 1) // Movement
        {
            ImGui::TextDisabled("Labels: [CS] client-side only  |  [SS] gameplay/network-affecting");
            ImGui::Columns(2, nullptr, false);
            SectionCard("MoveSpeed", "Locomotion", 240.f, [] {
                ToggleSwitch("Super speed [SS]", &Config::super_speed, "Changes movement state and may be network-visible.");
                if (Config::super_speed)
                {
                    ImGui::SliderFloat("Movement speed", &Config::Values::movespeed, 4500.f, 15000.f);
                    ImGui::SliderFloat("Air speed", &Config::Values::speedfactor, 1.f, 10.f);
                }
                else
                {
                    Config::Values::speedfactor = 1.f;
                    Config::Values::movespeed = 4500.f;
                }
                ToggleSwitch("ClickTP [SS]", &Config::click_tp, "Right-click to teleport to the surface under your crosshair.");
                ToggleSwitch("Frog mode [SS]", &Config::frog_mode, "Refills the jump counter.");
                ToggleSwitch("Auto respawn", &Config::auto_respawn, "Automatically respawns on death.");
            });

            ImGui::NextColumn();
            SectionCard("MovePhysics", "Physics & Survival", 240.f, [] {
                ToggleSwitch("Space bullets", &Config::space_bullets, "Removes gravity from bullets.");
                ToggleSwitch("No damage", &Config::no_damage, "Prevents taking damage locally.");
                ToggleSwitch("School shooter", &Config::school_shooter, "Allows shooting in lobby/countdown.");
            });
            ImGui::Columns(1);
        }
        else if (selectedTab == 2) // Visuals
        {
            ImGui::TextDisabled("Labels: [CS] client-side only  |  [SS] gameplay/network-affecting");
            ImGui::Columns(2, nullptr, false);
            SectionCard("VisWorld", "Camera & World", 275.f, [] {
                ToggleSwitch("X-Ray [CS]", &Config::wallhackz, "Shows player outlines through geometry.");
                ToggleSwitch("Fullbright [CS]", &Config::fullbright, "Brightens the scene.");
                ToggleSwitch("Low graphics / FPS boost [CS]", &Config::low_graphics, "Lowers texture/particle/AA quality.");
                ToggleSwitch("FOV adjust [CS]", &Config::fov_adjust, "Changes camera field of view.");
                ToggleSwitch("Spectator / Casting [CS]", &Config::casting_mode, "Shows player IDs and follows a selected player camera.");
                if (Config::fov_adjust)
                    ImGui::SliderFloat("FOV", &Config::Values::fov, 60.f, 160.f, "%.0f");
            });

            ImGui::NextColumn();
            SectionCard("VisCosmetic", "ESP, Crosshair & Cosmetics", 275.f, [] {
                ToggleSwitch("Player ESP [CS]", &Config::player_esp, "2D cornered boxes, health bars, names, and distances.");
                ToggleSwitch("Snaplines / Tracers [CS]", &Config::esp_tracers, "Lines from bottom center to live enemies.");
                ToggleSwitch("Offscreen arrows [CS]", &Config::offscreen_arrows, "Directional arrows pointing to offscreen enemies.");
                ToggleSwitch("Custom crosshair", &Config::custom_crosshair, "Theme-accented crosshair at screen center.");
                if (Config::custom_crosshair)
                {
                    ImGui::SliderFloat("Crosshair size", &Config::Values::crosshair_size, 3.f, 20.f, "%.0f px");
                    ImGui::SliderFloat("Crosshair gap", &Config::Values::crosshair_gap, 0.f, 14.f, "%.0f px");
                }
                ToggleSwitch("Trigger FOV circle", &Config::show_fov_circle, "Shows triggerbot radius around the crosshair.");
                ToggleSwitch("Monkey mode", &Config::monkey_mode, "Cosmetic rainbow weapon & UI effect.");
                ToggleSwitch("Rainbow menu", &Config::extra_rainbow_ui, "Animates menu accents with rainbow.");
            });
            ImGui::Columns(1);
        }
        else if (selectedTab == 3) // Players
        {
            SectionCard("PlayersList", "Live Session Players", 0.f, [] {
                DrawPlayersTable();
            });
        }
        else if (selectedTab == 4) // Fun
        {
            ImGui::Columns(2, nullptr, false);
            SectionCard("FunCat", "Cat & Chaos", 240.f, [] {
                ToggleSwitch("Cat mode [Exp]", &Config::cat_mode, "Experimental crouch and timed meow mode.");
                if (Config::cat_mode)
                    ImGui::SliderFloat("Meow interval", &Config::Values::cat_interval, 1.f, 60.f, "%.0f sec");
                ToggleSwitch("Cat auto play [Exp]", &Config::cat_auto_play, "Experimental autonomous movement and firing.");
                if (Config::cat_auto_play)
                    ImGui::SliderFloat("Cat fire rate", &Config::Values::cat_fire_rate, 1.f, 24.f, "%.0f");
                ToggleSwitch("Mace mode [CS]", &Config::mace_mode, "Minecraft Mace: jump on a player to smash-kill them and Wind Burst bounce.");
                ToggleSwitch("Name changer", &Config::name_changer, "Changes the local in-game name label only; the server/Steam name is authoritative.");
                if (Config::name_changer)
                {
                    ImGui::InputText("Name", Config::custom_name, sizeof(Config::custom_name));
                    if (ImGui::IsItemDeactivatedAfterEdit())
                        ApplyCustomName();
                    if (ImGui::Button("Apply name", ImVec2(-1.f, 0.f)))
                        ApplyCustomName();
                }
            });

            ImGui::NextColumn();
            SectionCard("FunChat", "Lobby & Chat", 240.f, [] {
                ToggleSwitch("Swearing bypass", &Config::swear_bypass, "Bypasses chat swear filter.");
                ToggleSwitch("Spam", &Config::spam, "Experimental chat spam.");
                ToggleSwitch("Dictatorship [Exp]", &Config::dictatorship, "Experimental vote-kick manipulation.");
                ToggleSwitch("Anti vote-kick", &Config::anti_vote_kick, "When a vote targets you, leave the server or close the game.");
                if (Config::anti_vote_kick)
                {
                    const char* actions[] = { "Leave server", "Close game" };
                    ImGui::Combo("Anti-VK action", &Config::anti_vote_kick_action, actions, IM_ARRAYSIZE(actions));
                }
                ToggleSwitch("Admin watch", &Config::admin_alerts, "Warn when a new player name looks like staff; this is only a heuristic.");
            });
            ImGui::Columns(1);
        }
        else if (selectedTab == 5) // HUD & Toasts
        {
            ImGui::Columns(2, nullptr, false);
            SectionCard("HudOverlays", "HUD & Minimap", 295.f, [] {
                ToggleSwitch("Net / Ping pill", &Config::net_overlay, "Shows FPS, live ping, and desync status.");
                ToggleSwitch("Performance overlay", &Config::performance_overlay, "Keeps HUD overlay visible.");
                ToggleSwitch("Show FPS", &Config::show_fps);
                ToggleSwitch("Hitmarkers [CS]", &Config::hitmarkers);
                DrawHitmarkerSoundControls();
                ToggleSwitch("Minimap", &Config::minimap);
                if (Config::minimap)
                {
                    ImGui::SliderFloat("Map range", &Config::Values::minimap_range, 10.f, 500.f, "%.0f m");
                    ImGui::SliderFloat("Map size", &Config::Values::minimap_size, 120.f, 320.f, "%.0f px");
                }
            });

            ImGui::NextColumn();
            SectionCard("ToastSettings", "Toast Notifications", 295.f, [] {
                ToggleSwitch("Enable toasts", &Config::toasts_enabled, "Show animated notifications on screen.");
                ToggleSwitch("Toast sound", &Config::toast_sound, "Play a short system sound when a toast appears.");
                ToggleSwitch("Player join / leave", &Config::toast_player_events, "Toast when players join or leave.");
                ToggleSwitch("Ping / desync / vote", &Config::toast_network_events, "Toast on high ping, server desync, connect/disconnect.");
                ImGui::Combo("Position", &Config::toast_position, kToastPositions, IM_ARRAYSIZE(kToastPositions));
                ImGui::SliderFloat("Duration", &Config::Values::toast_duration, 1.5f, 8.0f, "%.1f s");
                ImGui::SliderInt("Ping warn", &Config::Values::ping_warn_ms, 60, 400, "%d ms");
                if (ImGui::Button("Test Toast", ImVec2(-1.f, 28.f)))
                    Toasts::Push(Toasts::Type::Accent, "hpsInternalMenu", "Toast notifications are active!");
            });
            ImGui::Columns(1);
        }
        else // Settings
        {
            ImGui::Columns(2, nullptr, false);
            SectionCard("SettingsAppear", "Appearance & Themes", 295.f, [] {
                ImGui::Combo("Theme", &Config::theme_index, kThemeNames, IM_ARRAYSIZE(kThemeNames));
                if (IsPulsingTheme(Config::theme_index))
                    ImGui::SliderFloat("Pulse speed", &Config::Values::theme_pulse_speed, 0.3f, 4.0f, "%.1fx");
                ImGui::Combo("Font", &Config::font_index, kFontNames, IM_ARRAYSIZE(kFontNames));
                ImGui::SliderFloat("Opacity", &Config::Values::menu_opacity, 0.65f, 1.0f, "%.2f");
                ToggleSwitch("Menu animations", &Config::menu_animations);
                if (Config::menu_animations)
                    ImGui::SliderFloat("Anim speed", &Config::Values::menu_anim_speed, 1.f, 12.f, "%.1fx");
                ToggleSwitch("Startup screen", &Config::startup_screen, "Show hpsInternalMenu splash on launch.");
                ToggleSwitch("Startup sound", &Config::startup_sound, "Play synthesized chime on startup.");
                ToggleSwitch("Check for updates", &Config::auto_update, "Check GitHub Releases at startup and stage a newer DLL.");
                if (ImGui::Button("Replay Startup Screen", ImVec2(-1.f, 28.f)))
                    Startup::Trigger();
                if (ImGui::Button("Install UnityExplorer", ImVec2(-1.f, 28.f)))
                    InstallUnityExplorerPackage();
                ImGui::TextDisabled("Uses official MelonLoader IL2CPP + UnityExplorer packages.");
            });

            ImGui::NextColumn();
            SectionCard("SettingsConfig", "Keybinds & Config", 295.f, [] {
                ImGui::TextDisabled("Virtual-key codes (Insert=45, End=35)");
                ImGui::InputInt("Menu key", &Config::menu_key);
                ImGui::InputInt("Panic key", &Config::panic_key);
                Config::menu_key = (Config::menu_key < 1 || Config::menu_key > 255) ? VK_INSERT : Config::menu_key;
                Config::panic_key = (Config::panic_key < 1 || Config::panic_key > 255) ? VK_END : Config::panic_key;
                ImGui::Spacing();
                if (ImGui::Button("Save config", ImVec2(-1.f, 28.f)))
                    SaveMenuConfig();
                if (ImGui::Button("Load config", ImVec2(-1.f, 28.f)))
                    LoadMenuConfig();
                if (ImGui::Button("Enable All", ImVec2(-1.f, 28.f)))
                    for (bool* opt : Config::conf) *opt = true;
            });
            ImGui::Columns(1);
        }

        ImGui::EndChild();
        ImGui::TextDisabled("INSERT: Toggle Menu  |  END: Panic Disable  |  hpsInternalMenu v117");
    }
    ImGui::EndChild();

    ImGui::End();
}
