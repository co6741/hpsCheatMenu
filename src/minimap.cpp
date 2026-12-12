#include "../hdr/minimap.h"
#include "../hdr/gui.h"
#include "../hdr/config.h"
#include "../hdr/globals.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

namespace
{
    struct MapPoint
    {
        float x;
        float y;
        float z;
        float dist;
        bool local;
        bool dead;
        int32_t health;
        char name[64];
    };

    UnityEngine_Camera_o* TryGetCamera()
    {
        __try
        {
            UnityEngine_Camera_o* camera = Globals::Hax::oCurrent ? Globals::Hax::oCurrent() : nullptr;
            return camera ? camera : Globals::Hax::camera;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return nullptr;
        }
    }

    bool TryWorldToScreen(UnityEngine_Camera_o* camera, const UnityEngine_Vector3_o& world,
        UnityEngine_Vector3_o& screen)
    {
        __try
        {
            if (!camera || !Globals::Hax::oWorldToScreenPoint)
                return false;
            screen = Globals::Hax::oWorldToScreenPoint(camera, world, 0);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }
}

void Minimap::Render()
{
    if (!Config::minimap || !Globals::Gui::window)
        return;

    std::vector<Globals::PlayerSnapshot> snapshots;
    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        snapshots = Globals::Hax::playerSnapshots;
    }

    Vector3 center{};
    bool hasCenter = false;
    for (const auto& snapshot : snapshots)
    {
        if (snapshot.isLocal && snapshot.hasPosition)
        {
            center = snapshot.position;
            hasCenter = true;
            break;
        }
    }

    if (!hasCenter)
    {
        for (const auto& snapshot : snapshots)
        {
            if (snapshot.hasPosition)
            {
                center = snapshot.position;
                hasCenter = true;
                break;
            }
        }
    }

    if (!hasCenter)
        return;

    std::vector<MapPoint> points;
    points.reserve(snapshots.size());
    size_t aliveEnemies = 0;
    for (const auto& snapshot : snapshots)
    {
        if (!snapshot.hasPosition)
            continue;

        MapPoint pt{};
        pt.x = snapshot.position.x - center.x;
        pt.y = snapshot.position.y - center.y;
        pt.z = snapshot.position.z - center.z;
        pt.dist = std::sqrt(pt.x * pt.x + pt.y * pt.y + pt.z * pt.z);
        pt.local = snapshot.isLocal || (snapshot.player == Globals::Hax::localPlayer);
        pt.dead = snapshot.isDead;
        pt.health = snapshot.health;
        std::snprintf(pt.name, sizeof(pt.name), "%s", snapshot.name[0] ? snapshot.name : "Player");
        if (!pt.local && !pt.dead)
            ++aliveEnemies;
        points.push_back(pt);
    }

    const float size = std::max(130.f, std::min(Config::Values::minimap_size, 320.f));
    const float range = std::max(10.f, std::min(Config::Values::minimap_range, 500.f));
    const ImGuiIO& io = ImGui::GetIO();
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    const ImVec4 bg = style.Colors[ImGuiCol_WindowBg];

    ImGui::SetNextWindowPos(ImVec2(14.f, io.DisplaySize.y - size - 62.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(size + 24.f, size + 56.f), ImGuiCond_FirstUseEver);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("Radar Minimap", nullptr, flags))
    {
        ImGui::End();
        return;
    }

    const ImVec2 mapMin = ImGui::GetCursorScreenPos();
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float mapSize = std::max(110.f, std::min(size, std::min(available.x, available.y)));
    const ImVec2 min = mapMin;
    const ImVec2 max(min.x + mapSize, min.y + mapSize);
    const ImVec2 mapCenter(min.x + mapSize * 0.5f, min.y + mapSize * 0.5f);
    const float radius = mapSize * 0.5f - 10.f;
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Background & border
    const ImU32 bgCol = ImGui::ColorConvertFloat4ToU32(ImVec4(bg.x * 0.72f, bg.y * 0.72f, bg.z * 0.72f, 0.90f));
    const ImU32 borderCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.55f));
    const ImU32 gridCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.16f));

    draw->AddRectFilled(min, max, bgCol, 10.f);
    draw->AddRect(min, max, borderCol, 10.f, 0, 1.4f);

    // Concentric radar rings & crosshairs
    draw->AddCircle(mapCenter, radius * 0.33f, gridCol, 32, 1.0f);
    draw->AddCircle(mapCenter, radius * 0.66f, gridCol, 32, 1.0f);
    draw->AddCircle(mapCenter, radius, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.28f)), 48, 1.0f);
    draw->AddLine(ImVec2(mapCenter.x, min.y + 8.f), ImVec2(mapCenter.x, max.y - 8.f), gridCol);
    draw->AddLine(ImVec2(min.x + 8.f, mapCenter.y), ImVec2(max.x - 8.f, mapCenter.y), gridCol);

    // Rotating radar sweep with soft trail
    const float sweepAngle = std::fmod(static_cast<float>(ImGui::GetTime()) * 1.9f, 6.2831853f);
    for (int s = 0; s < 5; ++s)
    {
        const float a = sweepAngle - static_cast<float>(s) * 0.08f;
        const float alpha = 0.30f - static_cast<float>(s) * 0.055f;
        const ImVec2 endPt(mapCenter.x + std::cos(a) * radius, mapCenter.y - std::sin(a) * radius);
        draw->AddLine(mapCenter, endPt, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, alpha)), 1.6f);
    }

    // Header labels
    char countBuf[32]{};
    std::snprintf(countBuf, sizeof(countBuf), "RADAR (%zu)", aliveEnemies);
    draw->AddText(ImVec2(min.x + 8.f, min.y + 6.f), IM_COL32(225, 236, 255, 235), countBuf);

    char rangeBuf[24]{};
    std::snprintf(rangeBuf, sizeof(rangeBuf), "%.0fm", range);
    const ImVec2 rangeSz = ImGui::CalcTextSize(rangeBuf);
    draw->AddText(ImVec2(max.x - rangeSz.x - 8.f, max.y - rangeSz.y - 6.f), ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.85f)), rangeBuf);

    // Draw player blips
    for (const MapPoint& point : points)
    {
        float nx = (point.x / range) * radius;
        float ny = -(point.z / range) * radius;
        const float mag = std::sqrt(nx * nx + ny * ny);
        bool clamped = false;
        if (mag > radius)
        {
            nx = (nx / mag) * radius;
            ny = (ny / mag) * radius;
            clamped = true;
        }
        const ImVec2 dot(mapCenter.x + nx, mapCenter.y + ny);

        if (point.local)
        {
            const ImU32 localCol = ImGui::ColorConvertFloat4ToU32(accent);
            draw->AddCircleFilled(dot, 5.f, localCol);
            draw->AddCircle(dot, 7.5f, IM_COL32(255, 255, 255, 200), 16, 1.3f);
            continue;
        }

        if (point.dead)
        {
            draw->AddLine(ImVec2(dot.x - 3.f, dot.y - 3.f), ImVec2(dot.x + 3.f, dot.y + 3.f), IM_COL32(140, 145, 160, 180), 1.4f);
            draw->AddLine(ImVec2(dot.x + 3.f, dot.y - 3.f), ImVec2(dot.x - 3.f, dot.y + 3.f), IM_COL32(140, 145, 160, 180), 1.4f);
            continue;
        }

        const ImU32 enemyCol = clamped ? IM_COL32(255, 165, 65, 240) : IM_COL32(255, 75, 85, 255);
        draw->AddCircleFilled(dot, 4.2f, enemyCol);
        draw->AddCircle(dot, 6.f, IM_COL32(255, 255, 255, 160), 12, 1.f);

        // Elevation indicator (^ above, v below)
        const char* elev = point.y > 2.5f ? "^" : (point.y < -2.5f ? "v" : "");
        char tag[80]{};
        std::snprintf(tag, sizeof(tag), "%s%s %.0fm", point.name, elev, point.dist);
        const ImVec2 tagSz = ImGui::CalcTextSize(tag);
        const float tx = std::max(min.x + 4.f, std::min(dot.x - tagSz.x * 0.5f, max.x - tagSz.x - 4.f));
        const float ty = std::max(min.y + 18.f, std::min(dot.y + 6.f, max.y - tagSz.y - 4.f));
        draw->AddRectFilled(ImVec2(tx - 3.f, ty - 1.f), ImVec2(tx + tagSz.x + 3.f, ty + tagSz.y + 1.f), IM_COL32(8, 10, 16, 175), 3.f);
        draw->AddText(ImVec2(tx, ty), IM_COL32(240, 244, 255, 230), tag);
    }

    ImGui::Dummy(ImVec2(mapSize, mapSize));
    ImGui::End();
}

void Minimap::RenderESP()
{
    if ((!Config::player_esp && !Config::esp_tracers && !Config::offscreen_arrows) ||
        !Globals::Net::isConnected.load(std::memory_order_relaxed) ||
        !Globals::Net::gameStarted.load(std::memory_order_relaxed) ||
        !Globals::Gui::window || !Globals::Hax::oCurrent || !Globals::Hax::oWorldToScreenPoint)
        return;

    UnityEngine_Camera_o* camera = TryGetCamera();
    if (!camera)
        return;

    std::vector<Globals::PlayerSnapshot> snapshots;
    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        snapshots = Globals::Hax::playerSnapshots;
    }

    Vector3 localPosition{};
    bool hasLocalPosition = false;
    for (const auto& snapshot : snapshots)
    {
        if ((snapshot.isLocal || snapshot.player == Globals::Hax::localPlayer) && snapshot.hasPosition)
        {
            localPosition = snapshot.position;
            hasLocalPosition = true;
            break;
        }
    }

    const ImGuiIO& io = ImGui::GetIO();
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = style.Colors[ImGuiCol_CheckMark];
    const ImU32 accentCol = ImGui::ColorConvertFloat4ToU32(accent);
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    if (!draw)
        return;

    const float sw = io.DisplaySize.x;
    const float sh = io.DisplaySize.y;
    const ImVec2 screenCenter(sw * 0.5f, sh * 0.5f);

    for (const auto& snapshot : snapshots)
    {
        if (snapshot.isLocal || snapshot.player == Globals::Hax::localPlayer || !snapshot.hasPosition || snapshot.isDead)
            continue;

        UnityEngine_Vector3_o world{};
        world.fields.x = snapshot.position.x;
        world.fields.y = snapshot.position.y + 1.0f;
        world.fields.z = snapshot.position.z;
        UnityEngine_Vector3_o screen{};
        if (!TryWorldToScreen(camera, world, screen))
            continue;
        if (!std::isfinite(screen.fields.x) || !std::isfinite(screen.fields.y) || !std::isfinite(screen.fields.z))
            continue;

        float sx = screen.fields.x;
        float sy = sh - screen.fields.y;
        const bool inFront = screen.fields.z > 0.05f;
        const bool onScreen = inFront && sx >= 0.f && sx <= sw && sy >= 0.f && sy <= sh;

        if (!onScreen && Config::offscreen_arrows)
        {
            if (!inFront)
            {
                sx = sw - sx;
                sy = sh - sy;
            }
            float dx = sx - screenCenter.x;
            float dy = sy - screenCenter.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len > 1.f)
            {
                dx /= len;
                dy /= len;
                const float ringR = std::min(sw, sh) * 0.24f;
                const ImVec2 tip(screenCenter.x + dx * (ringR + 12.f), screenCenter.y + dy * (ringR + 12.f));
                const ImVec2 base(screenCenter.x + dx * ringR, screenCenter.y + dy * ringR);
                const ImVec2 perp(-dy * 7.f, dx * 7.f);
                const ImVec2 p1(base.x + perp.x, base.y + perp.y);
                const ImVec2 p2(base.x - perp.x, base.y - perp.y);
                draw->AddTriangleFilled(tip, p1, p2, IM_COL32(255, 80, 90, 220));
                draw->AddTriangle(tip, p1, p2, IM_COL32(255, 255, 255, 210), 1.2f);
            }
        }

        if (!inFront)
            continue;

        const ImVec2 head(sx, sy);
        if (Config::esp_tracers)
        {
            draw->AddLine(ImVec2(sw * 0.5f, sh - 8.f), head, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.72f)), 1.4f);
        }

        if (!Config::player_esp)
            continue;

        const float boxHeight = std::max(28.f, std::min(125.f, 950.f / screen.fields.z));
        const float boxWidth = boxHeight * 0.50f;
        const ImVec2 top(head.x - boxWidth * 0.5f, head.y - boxHeight);
        const ImVec2 bottom(head.x + boxWidth * 0.5f, head.y);

        // Cornered ESP box with dark outline
        const float cLen = std::max(5.f, boxWidth * 0.28f);
        const ImU32 boxCol = IM_COL32(255, 85, 95, 240);
        const ImU32 outCol = IM_COL32(0, 0, 0, 200);
        auto corner = [&](ImVec2 a, ImVec2 b, ImVec2 c) {
            draw->AddLine(a, b, outCol, 3.2f);
            draw->AddLine(a, c, outCol, 3.2f);
            draw->AddLine(a, b, boxCol, 1.6f);
            draw->AddLine(a, c, boxCol, 1.6f);
        };
        corner(top, ImVec2(top.x + cLen, top.y), ImVec2(top.x, top.y + cLen));
        corner(ImVec2(bottom.x, top.y), ImVec2(bottom.x - cLen, top.y), ImVec2(bottom.x, top.y + cLen));
        corner(ImVec2(top.x, bottom.y), ImVec2(top.x + cLen, bottom.y), ImVec2(top.x, bottom.y - cLen));
        corner(bottom, ImVec2(bottom.x - cLen, bottom.y), ImVec2(bottom.x, bottom.y - cLen));

        // Health bar on the left
        const int32_t maxHp = snapshot.maxHealth > 0 ? snapshot.maxHealth : 100;
        const float hpFrac = std::max(0.f, std::min(1.f, static_cast<float>(snapshot.health) / static_cast<float>(maxHp)));
        const float barX = top.x - 6.f;
        draw->AddRectFilled(ImVec2(barX - 1.f, top.y - 1.f), ImVec2(barX + 3.f, bottom.y + 1.f), IM_COL32(0, 0, 0, 200));
        const ImU32 hpCol = hpFrac > 0.5f ? IM_COL32(60, 230, 115, 245) : (hpFrac > 0.25f ? IM_COL32(245, 195, 50, 245) : IM_COL32(245, 65, 70, 245));
        const float fillTop = bottom.y - (bottom.y - top.y) * hpFrac;
        draw->AddRectFilled(ImVec2(barX, fillTop), ImVec2(barX + 2.f, bottom.y), hpCol);

        float distance = 0.f;
        if (hasLocalPosition)
        {
            const float dx = snapshot.position.x - localPosition.x;
            const float dy = snapshot.position.y - localPosition.y;
            const float dz = snapshot.position.z - localPosition.z;
            distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        char label[128]{};
        std::snprintf(label, sizeof(label), "%s  %.0fm",
            snapshot.name[0] ? snapshot.name : "Unknown", distance);
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        const ImVec2 textPos(head.x - textSize.x * 0.5f, top.y - textSize.y - 4.f);
        draw->AddRectFilled(ImVec2(textPos.x - 4.f, textPos.y - 2.f),
            ImVec2(textPos.x + textSize.x + 4.f, textPos.y + textSize.y + 2.f),
            IM_COL32(8, 12, 20, 200), 4.f);
        draw->AddRect(ImVec2(textPos.x - 4.f, textPos.y - 2.f),
            ImVec2(textPos.x + textSize.x + 4.f, textPos.y + textSize.y + 2.f),
            accentCol, 4.f, 0, 0.8f);
        draw->AddText(textPos, IM_COL32(245, 247, 255, 250), label);
    }
}
