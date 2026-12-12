using MelonLoader;
using Il2CppMovement;
using Il2CppMultiplayer.Entity.Client;
using Il2CppWeapon;
using UnityEngine;
using System.Collections.Generic;

namespace HpsInternalMenu.MelonLoader;

public sealed class HpsInternalMenuMod : MelonMod
{
    private bool _visible;
    private string? _failure;
    private bool _noclip;
    private bool _casting;
    private PlayerState? _castingTarget;
    private bool _esp;
    private bool _playerRadar;
    private bool _fovAdjust;
    private float _fov = 90f;
    private bool _superSpeed;
    private bool _frogMode;
    private float? _originalMoveSpeed;
    private float? _originalJumpFactor;
    private int? _originalJumpCount;
    private string _customName = string.Empty;
    private bool _noSpread;
    private bool _noRecoil;
    private bool _noReload;
    private bool _noWeaponBob;
    private bool _spaceBullets;
    private bool _aimAssist;
    private bool _triggerbot;
    private readonly Dictionary<MultiplayerWeapon, WeaponSnapshot> _weaponSnapshots = new();
    private readonly List<ToastMessage> _toasts = new();
    private readonly HashSet<ulong> _knownPlayers = new();
    private bool _playerSnapshotReady;
    private float _nextPlayerPoll;
    private int _selectedTab;
    private Rect _menuRect = new(70f, 60f, 860f, 590f);
    private bool _draggingMenu;
    private Vector2 _dragOffset;

    public override void OnInitializeMelon()
    {
        LoggerInstance.Msg("hpsInternalMenu MelonLoader foundation initialized.");
        LoggerInstance.Msg("Press F7 to toggle the ported module menu.");
    }

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.F7))
            _visible = !_visible;

        if (_noclip && PlayerMovement.Instance is null)
            DisableModule("Noclip", new InvalidOperationException("PlayerMovement.Instance is unavailable"));

        if (_casting && (SpectateMovement.Instance is null || _castingTarget is null))
            DisableModule("Casting mode", new InvalidOperationException("spectator runtime is unavailable"));

        if (_fovAdjust)
            ApplyFov();

        ApplyMovementModifiers();
        ApplyWeaponModifiers();
        ApplyCombatAssist();

        if (Time.unscaledTime >= _nextPlayerPoll)
        {
            _nextPlayerPoll = Time.unscaledTime + 0.5f;
            PollPlayers();
        }

        for (var i = _toasts.Count - 1; i >= 0; i--)
        {
            if (Time.unscaledTime >= _toasts[i].ExpiresAt)
                _toasts.RemoveAt(i);
        }
    }

    public override void OnGUI()
    {
        DrawToasts();
        if (_esp || _playerRadar)
            DrawPlayerOverlay();

        if (!_visible)
            return;

        HandleMenuDrag();
        ApplyMenuSkin();
        GUI.BeginGroup(new Rect(_menuRect.x - 70f, _menuRect.y - 60f, 1000f, 700f));
        GUI.Box(new Rect(70, 60, 860, 590), "hpsInternalMenu v117 Remastered");
        GUI.Box(new Rect(86, 76, 190, 558), string.Empty);
        GUI.Label(new Rect(104, 94, 150, 22), "hpsInternalMenu");
        GUI.Label(new Rect(104, 118, 150, 20), "v117 Remastered");
        GUI.Label(new Rect(104, 150, 150, 20), "STATUS");

        var nav = new[] { "Combat", "Movement", "Visuals", "Players", "Fun", "HUD & Toasts", "Settings" };
        for (var i = 0; i < nav.Length; i++)
        {
            if (GUI.Button(new Rect(98, 178 + i * 38, 166, 30), nav[i]))
                _selectedTab = i;
        }

        GUI.Label(new Rect(104, 474, 160, 20), "OFFLINE  |  -- ms");
        GUI.Label(new Rect(104, 498, 160, 20), $"FPS: {1f / Mathf.Max(Time.unscaledDeltaTime, 0.0001f):0}  |  Mods: 2");
        if (GUI.Button(new Rect(98, 542, 166, 28), "Disable All (END)"))
        {
            _noclip = _casting = _esp = _playerRadar = _superSpeed = _frogMode = false;
            _noSpread = _noRecoil = _noReload = _noWeaponBob = _spaceBullets = false;
            _aimAssist = _triggerbot = false;
            PushToast("Modules Disabled", "All managed modules turned off", ToastKind.Info, 3.8f);
        }

        GUI.BeginGroup(new Rect(292, 76, 620, 558));
        GUI.Box(new Rect(0, 0, 604, 540), string.Empty);
        GUI.Label(new Rect(18, 14, 360, 24), "Search modules...");
        if (GUI.Button(new Rect(430, 12, 110, 28), "ClickGUI Panels"))
            _visible = false;
        GUI.Button(new Rect(550, 12, 42, 28), "Hide");
        GUI.Label(new Rect(18, 52, 520, 22), $"{nav[Mathf.Clamp(_selectedTab, 0, nav.Length - 1)]}  |  [CS] client-only  |  [SS] replicated");
        GUI.Label(new Rect(18, 76, 520, 22), "Port foundation: ready  |  [SS] modules: none");

        if (GUI.Button(new Rect(18, 112, 180, 28), $"Noclip [CS]: {(_noclip ? "ON" : "OFF")}"))
            ToggleNoclip();
        if (GUI.Button(new Rect(208, 112, 210, 28), $"Casting [CS]: {(_casting ? "ON" : "OFF")}"))
            ToggleCasting();

        if (GUI.Button(new Rect(44, 146, 180, 28), $"Player ESP [CS]: {(_esp ? "ON" : "OFF")}"))
            _esp = !_esp;
        if (GUI.Button(new Rect(234, 146, 210, 28), $"Live radar [CS]: {(_playerRadar ? "ON" : "OFF")}"))
            _playerRadar = !_playerRadar;
        if (GUI.Button(new Rect(44, 180, 180, 28), $"FOV adjust [CS]: {(_fovAdjust ? "ON" : "OFF")}"))
            _fovAdjust = !_fovAdjust;
        GUI.Label(new Rect(234, 184, 70, 22), $"FOV {_fov:0}");
        _fov = GUI.HorizontalSlider(new Rect(300, 190, 140, 16), _fov, 60f, 140f);
        if (GUI.Button(new Rect(44, 212, 180, 24), "Test toast"))
            PushToast("Test", "MelonLoader toast system is working", ToastKind.Info, 3.8f);
        if (GUI.Button(new Rect(234, 212, 210, 24), $"Super speed [CS]: {(_superSpeed ? "ON" : "OFF")}"))
            _superSpeed = !_superSpeed;
        if (GUI.Button(new Rect(44, 240, 180, 24), $"Frog mode [CS]: {(_frogMode ? "ON" : "OFF")}"))
            _frogMode = !_frogMode;
        if (GUI.Button(new Rect(234, 240, 210, 24), $"No spread [CS]: {(_noSpread ? "ON" : "OFF")}"))
            _noSpread = !_noSpread;
        if (GUI.Button(new Rect(44, 268, 180, 24), $"No recoil [CS]: {(_noRecoil ? "ON" : "OFF")}"))
            _noRecoil = !_noRecoil;
        if (GUI.Button(new Rect(234, 268, 210, 24), $"No reload [CS]: {(_noReload ? "ON" : "OFF")}"))
            _noReload = !_noReload;
        if (GUI.Button(new Rect(44, 296, 180, 24), $"Aim assist [CS]: {(_aimAssist ? "ON" : "OFF")}"))
            _aimAssist = !_aimAssist;
        if (GUI.Button(new Rect(234, 296, 210, 24), $"Triggerbot [CS]: {(_triggerbot ? "ON" : "OFF")}"))
            _triggerbot = !_triggerbot;
        if (GUI.Button(new Rect(44, 324, 180, 24), $"No weapon bob [CS]: {(_noWeaponBob ? "ON" : "OFF")}"))
            _noWeaponBob = !_noWeaponBob;
        if (GUI.Button(new Rect(234, 324, 210, 24), $"No bullet gravity [CS]: {(_spaceBullets ? "ON" : "OFF")}"))
            _spaceBullets = !_spaceBullets;

        GUI.Label(new Rect(44, 352, 390, 22), "Players / spectator targets [CS]:");
        var y = 378f;
        try
        {
            foreach (var player in PlayerState.PlayerStates)
            {
                if (player is null || player.IsLocal || !player.CanSpectate)
                    continue;
                var label = $"{player.Username} [{player.SteamId}]";
                if (GUI.Button(new Rect(44, y, 400, 24), label))
                    StartCasting(player);
                y += 28f;
                if (y > 404f)
                    break;
            }
        }
        catch (Exception ex)
        {
            DisableModule("Casting mode", ex);
        }

        if (_casting && GUI.Button(new Rect(234, 430, 210, 24), "Stop casting [CS]"))
            StopCasting();
        GUI.Label(new Rect(44, 430, 80, 22), "Name [CS]");
        _customName = GUI.TextField(new Rect(100, 430, 120, 22), _customName);
        if (GUI.Button(new Rect(44, 456, 180, 24), "Apply name [CS]"))
            ApplyName();
        if (!string.IsNullOrWhiteSpace(_failure))
            GUI.Label(new Rect(234, 456, 420, 22), $"FAILURE: {_failure}");
        GUI.EndGroup();
    }

    private void HandleMenuDrag()
    {
        var e = Event.current;
        var header = new Rect(_menuRect.x, _menuRect.y, _menuRect.width, 38f);
        if (e.type == EventType.MouseDown && e.button == 0 && header.Contains(e.mousePosition))
        {
            _draggingMenu = true;
            _dragOffset = e.mousePosition - new Vector2(_menuRect.x, _menuRect.y);
            e.Use();
        }
        else if (e.type == EventType.MouseDrag && _draggingMenu && e.button == 0)
        {
            _menuRect.position = e.mousePosition - _dragOffset;
            _menuRect.x = Mathf.Clamp(_menuRect.x, 8f, Mathf.Max(8f, Screen.width - _menuRect.width - 8f));
            _menuRect.y = Mathf.Clamp(_menuRect.y, 8f, Mathf.Max(8f, Screen.height - _menuRect.height - 8f));
            e.Use();
        }
        else if (e.type == EventType.MouseUp && e.button == 0)
        {
            _draggingMenu = false;
        }
    }

    private static void ApplyMenuSkin()
    {
        GUI.skin.box.fontSize = 14;
        GUI.skin.box.alignment = TextAnchor.UpperLeft;
        GUI.skin.button.fontSize = 13;
        GUI.skin.button.alignment = TextAnchor.MiddleLeft;
        GUI.skin.label.fontSize = 13;
        GUI.skin.label.normal.textColor = new Color(0.78f, 0.82f, 0.90f, 1f);
        GUI.backgroundColor = new Color(0.055f, 0.068f, 0.095f, 0.98f);
        GUI.contentColor = new Color(0.95f, 0.97f, 1f, 1f);
    }

    private void PollPlayers()
    {
        try
        {
            var current = new HashSet<ulong>();
            foreach (var player in PlayerState.PlayerStates)
            {
                if (player is null || player.IsLocal)
                    continue;
                current.Add(player.SteamId);
                if (_playerSnapshotReady && !_knownPlayers.Contains(player.SteamId))
                    PushToast("Player joined", $"{player.Username} [{player.SteamId}]", ToastKind.Success, 3.8f);
            }

            if (_playerSnapshotReady)
            {
                foreach (var oldId in _knownPlayers)
                {
                    if (!current.Contains(oldId))
                        PushToast("Player left", $"Player [{oldId}] left", ToastKind.Info, 3.8f);
                }
            }

            _knownPlayers.Clear();
            foreach (var id in current)
                _knownPlayers.Add(id);
            _playerSnapshotReady = true;
        }
        catch (Exception ex)
        {
            DisableModule("Player events", ex);
        }
    }

    private void PushToast(string title, string message, ToastKind kind, float duration)
    {
        _toasts.Add(new ToastMessage(title, message, kind, Time.unscaledTime + duration));
        if (_toasts.Count > 6)
            _toasts.RemoveAt(0);
    }

    private void DrawToasts()
    {
        var y = 24f;
        foreach (var toast in _toasts)
        {
            var color = toast.Kind switch
            {
                ToastKind.Success => Color.green,
                ToastKind.Failure => Color.red,
                _ => Color.cyan
            };
            GUI.color = color;
            GUI.Box(new Rect(Screen.width - 370f, y, 340f, 58f), string.Empty);
            GUI.Label(new Rect(Screen.width - 356f, y + 8f, 310f, 20f), toast.Title);
            GUI.color = Color.white;
            GUI.Label(new Rect(Screen.width - 356f, y + 29f, 310f, 20f), toast.Message);
            y += 66f;
        }
        GUI.color = Color.white;
    }

    private void ApplyFov()
    {
        try
        {
            var camera = Camera.main;
            if (camera is null)
                return;
            camera.fieldOfView = Mathf.Clamp(_fov, 60f, 140f);
        }
        catch (Exception ex)
        {
            _fovAdjust = false;
            DisableModule("FOV adjust", ex);
        }
    }

    private void ApplyMovementModifiers()
    {
        try
        {
            var movement = PlayerMovement.Instance;
            if (movement is null)
                return;

            if (_superSpeed)
            {
                _originalMoveSpeed ??= movement.moveSpeedFactor;
                movement.moveSpeedFactor = _originalMoveSpeed.Value * 2.5f;
            }
            else if (_originalMoveSpeed.HasValue)
            {
                movement.moveSpeedFactor = _originalMoveSpeed.Value;
                _originalMoveSpeed = null;
            }

            if (_frogMode)
            {
                _originalJumpFactor ??= movement.jumpFactor;
                _originalJumpCount ??= movement.maxJumpCount;
                movement.jumpFactor = _originalJumpFactor.Value * 1.25f;
                movement.maxJumpCount = Math.Max(_originalJumpCount.Value, 99);
            }
            else if (_originalJumpFactor.HasValue || _originalJumpCount.HasValue)
            {
                if (_originalJumpFactor.HasValue)
                    movement.jumpFactor = _originalJumpFactor.Value;
                if (_originalJumpCount.HasValue)
                    movement.maxJumpCount = _originalJumpCount.Value;
                _originalJumpFactor = null;
                _originalJumpCount = null;
            }
        }
        catch (Exception ex)
        {
            _superSpeed = false;
            _frogMode = false;
            DisableModule("Movement modifiers", ex);
        }
    }

    private void ApplyWeaponModifiers()
    {
        if (!_noSpread && !_noRecoil && !_noReload && !_noWeaponBob && !_spaceBullets)
        {
            RestoreWeaponModifiers();
            return;
        }

        try
        {
            var local = PlayerState.LocalPlayer;
            if (local is null || local.weapons is null)
                return;

            foreach (var weapon in local.weapons)
            {
                if (weapon is null)
                    continue;
                if (!_weaponSnapshots.ContainsKey(weapon))
                    _weaponSnapshots[weapon] = new WeaponSnapshot(weapon);

                var original = _weaponSnapshots[weapon];
                weapon.spreadAngle = _noSpread ? 0f : original.SpreadAngle;
                weapon.shootRotX = _noRecoil ? 0f : original.ShootRotX;
                weapon.shootRotYMultiplier = _noRecoil ? 0f : original.ShootRotYMultiplier;
                weapon.shootRotZMultiplier = _noRecoil ? 0f : original.ShootRotZMultiplier;
                weapon.reloadTime = _noReload ? 0f : original.ReloadTime;
                weapon.reloadTimet = _noReload ? 0f : original.ReloadTimet;
                weapon.desiredBob = _noWeaponBob ? Vector3.zero : original.DesiredBob;
                weapon.useGravity = _spaceBullets ? false : original.UseGravity;
            }
        }
        catch (Exception ex)
        {
            _noSpread = false;
            _noRecoil = false;
            _noReload = false;
            RestoreWeaponModifiers();
            DisableModule("Weapon modifiers", ex);
        }
    }

    private void ApplyCombatAssist()
    {
        if (!_aimAssist && !_triggerbot)
        {
            StopTrigger();
            return;
        }

        try
        {
            var local = PlayerState.LocalPlayer;
            var camera = Camera.main;
            var manager = local?.WeaponManager;
            if (local is null || camera is null || manager is null)
            {
                StopTrigger();
                return;
            }

            var target = FindCrosshairTarget(camera);
            if (target is null)
            {
                StopTrigger();
                return;
            }

            if (_aimAssist)
            {
                var aimPoint = target.head is not null ? target.head.position : target.playerTransform.position + Vector3.up;
                var direction = aimPoint - camera.transform.position;
                if (direction.sqrMagnitude > 0.001f)
                    camera.transform.rotation = Quaternion.Slerp(camera.transform.rotation, Quaternion.LookRotation(direction), 0.18f);
            }

            if (_triggerbot)
            {
                manager.Shoot(camera.transform.forward, 1, EShootingResult.EResultOk);
            }
        }
        catch (Exception ex)
        {
            _aimAssist = false;
            _triggerbot = false;
            StopTrigger();
            DisableModule("Combat assist", ex);
        }
    }

    private PlayerState? FindCrosshairTarget(Camera camera)
    {
        PlayerState? best = null;
        var bestDistance = 70f;
        var center = new Vector2(Screen.width * 0.5f, Screen.height * 0.5f);
        foreach (var player in PlayerState.PlayerStates)
        {
            if (player is null || player.IsLocal || player.playerTransform is null)
                continue;
            var point = camera.WorldToScreenPoint(player.head is not null ? player.head.position : player.playerTransform.position + Vector3.up);
            if (point.z <= 0f)
                continue;
            var distance = Vector2.Distance(center, new Vector2(point.x, point.y));
            if (distance < bestDistance)
            {
                best = player;
                bestDistance = distance;
            }
        }
        return best;
    }

    private void StopTrigger()
    {
    }

    private void RestoreWeaponModifiers()
    {
        foreach (var pair in _weaponSnapshots)
        {
            try
            {
                pair.Key.spreadAngle = pair.Value.SpreadAngle;
                pair.Key.shootRotX = pair.Value.ShootRotX;
                pair.Key.shootRotYMultiplier = pair.Value.ShootRotYMultiplier;
                pair.Key.shootRotZMultiplier = pair.Value.ShootRotZMultiplier;
                pair.Key.reloadTime = pair.Value.ReloadTime;
                pair.Key.reloadTimet = pair.Value.ReloadTimet;
                pair.Key.desiredBob = pair.Value.DesiredBob;
                pair.Key.useGravity = pair.Value.UseGravity;
            }
            catch { /* Unity may have destroyed this weapon between frames. */ }
        }
        _weaponSnapshots.Clear();
    }

    private void DrawPlayerOverlay()
    {
        try
        {
            var camera = Camera.main;
            if (camera is null)
                return;

            var index = 0;
            foreach (var player in PlayerState.PlayerStates)
            {
                if (player is null || player.IsLocal || player.playerTransform is null)
                    continue;

                var screen = camera.WorldToScreenPoint(player.playerTransform.position + Vector3.up * 1.8f);
                if (screen.z <= 0f)
                    continue;

                var x = screen.x;
                var y = Screen.height - screen.y;
                var label = $"[{index}] {player.Username}  {Vector3.Distance(camera.transform.position, player.playerTransform.position):0}m";
                if (_esp)
                {
                    GUI.color = Color.white;
                    GUI.Label(new Rect(x - 90f, y - 18f, 260f, 24f), label);
                }

                if (_playerRadar)
                {
                    GUI.color = Color.cyan;
                    GUI.Label(new Rect(18f, 84f + index * 20f, 360f, 20f),
                        $"{index}: {player.Username}  ({screen.x:0}, {screen.y:0})");
                }
                index++;
            }
            GUI.color = Color.white;
        }
        catch (Exception ex)
        {
            _esp = false;
            _playerRadar = false;
            DisableModule("Player visuals", ex);
        }
    }

    private void ToggleNoclip()
    {
        try
        {
            var movement = PlayerMovement.Instance;
            if (movement is null)
                throw new InvalidOperationException("PlayerMovement.Instance is unavailable");
            movement.ChangeNoClip();
            _noclip = movement.IsNoclip();
        }
        catch (Exception ex)
        {
            _noclip = false;
            DisableModule("Noclip", ex);
        }
    }

    private void ToggleCasting()
    {
        if (_casting)
        {
            StopCasting();
            return;
        }

        try
        {
            foreach (var player in PlayerState.PlayerStates)
            {
                if (player is not null && !player.IsLocal && player.CanSpectate)
                {
                    StartCasting(player);
                    return;
                }
            }
            throw new InvalidOperationException("no spectatable players available");
        }
        catch (Exception ex)
        {
            DisableModule("Casting mode", ex);
        }
    }

    private void StartCasting(PlayerState target)
    {
        var spectate = SpectateMovement.Instance;
        if (spectate is null)
            throw new InvalidOperationException("SpectateMovement.Instance is unavailable");
        spectate.SetToLocal(target);
        spectate.StartSpect();
        _castingTarget = target;
        _casting = true;
        LoggerInstance.Msg($"Casting target selected: {target.Username} [{target.SteamId}]");
    }

    private void StopCasting()
    {
        try { SpectateMovement.Instance?.StopSpect(true); }
        catch (Exception ex) { DisableModule("Casting mode", ex); }
        _castingTarget = null;
        _casting = false;
    }

    private void ApplyName()
    {
        try
        {
            var name = _customName.Trim();
            if (name.Length is < 1 or > 24)
                throw new ArgumentException("name must be 1-24 characters");
            var local = PlayerState.LocalPlayer;
            if (local is null)
                throw new InvalidOperationException("local player is unavailable");
            local.Username = name;
            local.DisplayName();
            PushToast("Name [CS]", $"Changed local display name to {name}", ToastKind.Success, 3.8f);
        }
        catch (Exception ex)
        {
            DisableModule("Name changer", ex);
        }
    }

    internal void DisableModule(string module, Exception exception)
    {
        var reason = exception.Message.Replace('\n', ' ').Trim();
        if (reason.Length > 120)
            reason = reason[..120];
        _failure = $"{module}: {reason}";
        PushToast("FAILURE", $"{module}: {reason}", ToastKind.Failure, 5f);
        LoggerInstance.Error($"{module} disabled: {reason}");
    }

    private enum ToastKind { Info, Success, Failure }

    private readonly record struct ToastMessage(string Title, string Message, ToastKind Kind, float ExpiresAt);

    private sealed class WeaponSnapshot
    {
        public WeaponSnapshot(MultiplayerWeapon weapon)
        {
            SpreadAngle = weapon.spreadAngle;
            ShootRotX = weapon.shootRotX;
            ShootRotYMultiplier = weapon.shootRotYMultiplier;
            ShootRotZMultiplier = weapon.shootRotZMultiplier;
            ReloadTime = weapon.reloadTime;
            ReloadTimet = weapon.reloadTimet;
            DesiredBob = weapon.desiredBob;
            UseGravity = weapon.useGravity;
        }

        public float SpreadAngle { get; }
        public float ShootRotX { get; }
        public float ShootRotYMultiplier { get; }
        public float ShootRotZMultiplier { get; }
        public float ReloadTime { get; }
        public float ReloadTimet { get; }
        public Vector3 DesiredBob { get; }
        public bool UseGravity { get; }
    }
}
