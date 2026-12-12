#pragma once
#include <Windows.h>
#include "il2cpp.h"

namespace Config
{
    inline bool spam = false; // Supposed to allow for chat spam, still in testing phase
    inline bool full_auto = false; // Makes all guns shoot full auto
    inline bool frog_mode = false; // Infinite jumps
    inline bool wallhackz = false; // ESP
    inline bool no_damage = false; // Takes no damage
    inline bool aim_assist = false; // Gives you aim assist (NOT AIMBOT BUT AIM ASSIST)
    inline bool auto_shoot = false; // Fires when a valid target is in range
    inline bool triggerbot = false; // Fires when crosshair is over a target
    inline bool no_spread = false; // Removes weapon spread/bloom
    inline bool no_weapon_bob = false; // Removes weapon sway and bobbing
    inline bool fast_bullets = false; // Multiplies bullet velocity
    inline bool damage_boost = false; // Multiplies bullet damage [CS]
    inline bool multi_bullet = false; // Fires multiple bullets per shot
    inline bool super_speed = false; // Makes you the Flash
    inline bool click_tp = false; // Right-click teleport to the aimed surface
    inline bool dictatorship = false; // So you a fan of putin?
    inline bool swear_bypass = false; // Bypasses the cursing check (aka I can freely say niggas in paris)
    inline bool space_bullets = false; // Removes the gravity from all bullets
    inline bool fast_firerate = false; // Makes the fire rate EXTRAAA FAST
    inline bool school_shooter = false; // Lol this one allows you to shoot in the lobby and while the game count down is on
    inline bool disable_recoil = false; // No recoil as the name suggests
    inline bool instant_reload = false; // Makes the reload time to 0.f;
    inline bool semi_auto = false; // Requires a fresh trigger press for each shot
    inline bool armor_piercing = false; // Increases bullet wall penetration (seemingly allowing you to shoot through walls)
    inline bool explosive_melees = false; // Supposed to spawn explosive bullets but currently not working
    inline bool explosive_bullets = false; // My personal favorite, makes all your bullets explosive lol
    inline bool hitmarkers = false;
    inline bool hitmarker_sound = true; // Built-in beep unless a custom sound is selected
    inline char hitmarker_sound_path[260]{};
    inline int hitmarker_sound_duration_ms = 80;
    inline bool fov_adjust = false;
    inline bool low_graphics = false;
    inline bool fullbright = false;
    inline bool show_fps = true;
    inline bool monkey_mode = false;
    inline bool extra_rainbow_ui = false;
    inline bool banana_mode = false; // Temporary cosmetic/gameplay easter egg state.
    inline bool performance_overlay = false;
    inline bool net_overlay = true;
    inline bool compact_clickgui = false;
    inline bool minimap = true;
    inline bool player_esp = false;
    inline bool casting_mode = false;
    inline int casting_target_id = -1;
    inline bool esp_tracers = false;
    inline bool offscreen_arrows = false;
    inline bool custom_crosshair = false;
    inline bool show_fov_circle = false;
    inline bool auto_respawn = false;
    inline bool cat_mode = false;
    inline bool cat_auto_play = false;
    inline bool mace_mode = false;
    inline bool menu_animations = true;
    inline bool startup_screen = true;
    inline bool startup_sound = true;
    inline bool auto_update = true;
    inline bool toasts_enabled = true;
    inline bool toast_sound = true;
    inline bool toast_player_events = true;
    inline bool toast_network_events = true;
    inline bool anti_vote_kick = false;
    inline int anti_vote_kick_action = 0; // 0 = leave server, 1 = close game
    inline bool admin_alerts = false; // Warn when a likely admin/moderator joins.
    inline bool name_changer = false;
    inline char custom_name[64]{};
    inline int toast_position = 0; // 0 = Top-Right, 1 = Bottom-Right
    inline int theme_index = 0;
    inline int font_index = 4; // Segoe UI by default
    inline int menu_key = VK_INSERT;
    inline int panic_key = VK_END;
    inline int fire_rate_preset = 0;
    inline bool* conf[] = {
        &spam, &full_auto, &auto_shoot, &frog_mode, &no_damage, &aim_assist, &super_speed, &swear_bypass,
        &space_bullets, &fast_firerate, &school_shooter, &disable_recoil, &instant_reload,
        &armor_piercing, &explosive_melees, &explosive_bullets, &hitmarkers, &hitmarker_sound, &dictatorship, &wallhackz, &low_graphics, &fullbright,
        &semi_auto, &extra_rainbow_ui, &performance_overlay, &net_overlay, &compact_clickgui, &minimap, &player_esp, &casting_mode, &auto_respawn, &cat_mode, &cat_auto_play, &mace_mode,
        &triggerbot, &no_spread, &no_weapon_bob, &fast_bullets, &damage_boost, &multi_bullet, &click_tp,
        &esp_tracers, &offscreen_arrows, &custom_crosshair, &show_fov_circle, &toast_sound, &name_changer, &anti_vote_kick, &admin_alerts, &banana_mode, &auto_update
    }; // PLEASE NEVER LISTEN TO VANY AGAIN (more emphasis on this btw)

    namespace Values
    {
        inline float firerate = 10.f;
        inline float speedfactor = 1.f;
        inline float movespeed = 4500.f;
        inline float recoil_scale = 0.f;
        inline float shotgun_spread_scale = 1.f;
        inline float fov = 90.f;
        inline float menu_opacity = 0.97f;
        inline float minimap_range = 80.f;
        inline float minimap_size = 180.f;
        inline float cat_interval = 10.f;
        inline float cat_fire_rate = 8.f;
        inline float aim_range = 150.f;
        inline float aim_strength = 0.65f;
        inline float trigger_radius_px = 32.f;
        inline float bullet_speed_mult = 2.5f;
        inline float damage_mult = 2.0f;
        inline int bullet_count = 3;
        inline float crosshair_size = 8.f;
        inline float crosshair_gap = 4.f;
        inline float menu_anim_speed = 6.f;
        inline float theme_pulse_speed = 1.4f;
        inline float toast_duration = 3.8f;
        inline int ping_warn_ms = 140;
    }
}
