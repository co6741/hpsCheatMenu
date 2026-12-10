#pragma once

#include <Windows.h>

namespace Offsets {
    inline uintptr_t CheckMultiplayerGameModeStarted = 0x4a2740;

    namespace Chat
    {
        inline uintptr_t SwearCheck = 0x2d7a90;
        inline uintptr_t AddChat = 0x2d6340;
    }

    namespace Firearms
    {
        inline uintptr_t Reload = 0x422440;
        inline uintptr_t CreateBullet = 0x41fbb0; // GunShoot in the current build
        inline uintptr_t CreateExplosiveBullet = 0x41cad0;
        inline uintptr_t GunHit = 0x41f4a0;
        inline uintptr_t Hit = 0x420720;
        inline uintptr_t CalculateRecoil = 0x422170; // RecoilGun in the current build
        inline uintptr_t Firearms_Update = 0x4233a0;
    }

    namespace Bullet
    {
        inline uintptr_t Initialization = 0x2efa50;
    }

    namespace ClientPlayer
    {
        inline uintptr_t Update = 0x4e7290;
        inline uintptr_t TakeDamage = 0x4e6550;
    }

    namespace NetworkManager
    {
        inline uintptr_t Instance = 0x4a9cd0;
        inline uintptr_t DisconnectClient = 0x4a3820;
    }

    namespace PlayerMovement
    {
        inline uintptr_t Update = 0x504e10;
    }

    namespace VoteKicking
    {
        inline uintptr_t Update = 0x2e9a30;
    }

    namespace Unity
    {
        inline uintptr_t transform = 0x17965e0;
        inline uintptr_t position = 0x17a9290;
        inline uintptr_t current = 0x17742c0;
        inline uintptr_t WorldToScreen = 0x1773f00;
    }

    namespace QualitySettings
    {
        inline uintptr_t SetMasterTextureLimit = 0x1789190;
        inline uintptr_t SetSoftParticles = 0x1789250;
        inline uintptr_t SetVSyncCount = 0x1789290;
        inline uintptr_t SetAntiAliasing = 0x1789150;
    }

    namespace Outline
    {
        inline uintptr_t onEnable = 0x2ec910;
        inline uintptr_t onDisable = 0x2ec7f0;
    }
}
