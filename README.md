# Banana Shooter Mod Menu — v117

This repository contains the C++ source for the menu and its runtime hooks.
It is intended for offline/private testing and experimentation. Game binaries,
crash dumps, personal logs, and generated build output are intentionally not
tracked.

## Features
The menu currently includes visual, HUD, toast, movement, and combat modules.
Combat modules are guarded with finite-value checks because invalid weapon or
bullet state can destabilize Unity physics. Network telemetry is read-only.

See `hdr/config.h` for the complete runtime configuration list.

```c++
namespace Config
{
    inline bool spam = false; // Supposed to allow for chat spam, still in testing phase
    inline bool frog_mode = false; // Infinite jumps
    inline bool aim_assist = false; // Gives you aim assist (NOT AIMBOT BUT AIM ASSIST)
    inline bool super_speed = false; // Makes you the Flash
    inline bool swear_bypass = false; // Bypasses the cursing check (aka I can freely say niggas in paris)
    inline bool space_bullets = false; // Removes the gravity from all bullets
    inline bool fast_firerate = false; // Makes the fire rate EXTRAAA FAST
    inline bool school_shooter = false; // Lol this one allows you to shoot in the lobby and while the game count down is on
    inline bool disable_recoil = false; // No recoil as the name suggests
    inline bool instant_reload = false; // Makes the reload time to 0.f;
    inline bool armor_piercing = false; // Increases bullet wall penetration (seemingly allowing you to shoot through walls)
    inline bool explosive_melees = false; // Supposed to spawn explosive bullets but currently not working
    inline bool explosive_bullets = false; // My personal favorite, makes all your bullets explosive lol
}
```

## Stability notes

- Test combat modules one at a time after game updates.
- Keep a clean copy of the game files for comparison.
- Do not commit `GameAssembly.dll`, Unity player files, crash dumps, or local
  output logs.

## Compiling
Honestly if you don't know how to compile a C++ project, then maybe you shouldn't be here.

Open `hp'sInternal.sln` in Visual Studio and build the `Release | x64`
configuration. The DLL is emitted under `build/` and is ignored by Git.

## GitHub connectivity test

This line verifies that a small documentation update can be committed and
pushed to the repository without changing the DLL or release assets.
