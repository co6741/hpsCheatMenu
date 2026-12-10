#pragma once

#include "il2cpp.h"
#include "gui.h"
#include <vector>
#include <mutex>
#include <atomic>

namespace Globals
{
    struct PlayerSnapshot
    {
        Multiplayer_Client_ClientPlayer_o* player{ nullptr };
        uint16_t id{ 0 };
        uint64_t steamId{ 0 };
        int32_t health{ 0 };
        int32_t maxHealth{ 0 };
        uint16_t kills{ 0 };
        uint16_t deaths{ 0 };
        bool isLocal{ false };
        bool isDead{ false };
        Vector3 position{};
        bool hasPosition{ false };
        ULONGLONG lastSeenMs{ 0 };
        char name[64]{};
    };

    namespace Net
    {
        inline std::atomic<bool> isConnected{ false };
        inline std::atomic<bool> gameStarted{ false };
        inline std::atomic<bool> isDesynced{ false };
        inline std::atomic<int32_t> pingMs{ -1 };
        inline std::atomic<int32_t> rawRttMs{ -1 };
        inline std::atomic<uint16_t> clientTick{ 0 };
        inline std::atomic<uint16_t> serverTick{ 0 };
        inline std::atomic<uint16_t> tickTolerance{ 0 };
        inline std::atomic<int32_t> tickDrift{ 0 };
        inline std::atomic<int32_t> bytesUp{ 0 };
        inline std::atomic<int32_t> bytesDown{ 0 };
    }

    namespace Hax
    {
        inline uintptr_t gameAssembly{ NULL };
        inline uintptr_t unityEngine{ NULL };
        inline Multiplayer_Client_ClientPlayer_o* localPlayer{ NULL };
        inline UnityEngine_Camera_o* camera{ NULL };
        inline std::mutex playerListMutex{};
        inline std::vector<Multiplayer_Client_ClientPlayer_o*> playerList{};
        inline std::vector<PlayerSnapshot> playerSnapshots{};
        inline std::atomic<ULONGLONG> hitmarkerUntil{ 0 };

        inline tCreateExplosiveBullet oCreateExplosiveBullet{ NULL };
        inline tAddChat oAddChat{ NULL };
        inline tTransform oTransform{ NULL };
        inline tPosition oPosition{ NULL };
        inline tCurrent oCurrent{ NULL };
        inline tWorldToScreenPoint oWorldToScreenPoint{ NULL };
        inline tOnEnable oOnEnable{ NULL };
        inline tOnEnable oOnDisable{ NULL };
        inline Multiplayer_NetworkManager_o*(__fastcall* oNetworkManagerInstance)(MethodInfo*){ NULL };
        inline void(__fastcall* oDisconnectClient)(Multiplayer_NetworkManager_o*, MethodInfo*){ NULL };
        inline void(__fastcall* oSetMasterTextureLimit)(int32_t, MethodInfo*){ NULL };
        inline void(__fastcall* oSetSoftParticles)(bool, MethodInfo*){ NULL };
        inline void(__fastcall* oSetVSyncCount)(int32_t, MethodInfo*){ NULL };
        inline void(__fastcall* oSetAntiAliasing)(int32_t, MethodInfo*){ NULL };
    }

    namespace Gui
    {
        inline Present oPresent;
        inline std::atomic_bool requestUnload{ false };
        inline std::atomic_bool presentActive{ false };
        inline HWND window = NULL;
        inline std::atomic_bool menuOpen{ false };
        inline WNDPROC oWndProc;
        inline ID3D11Device* pDevice = NULL;
        inline ID3D11DeviceContext* pContext = NULL;
        inline ID3D11RenderTargetView* mainRenderTargetView;

        inline ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoCollapse;

    }

    // Let's hope I don't need to use this
    namespace Backup
    {

    }
}
