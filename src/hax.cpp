#include <MinHook.h>
#include <iostream>
#include <mutex>
#include <windef.h>
#include <cmath>
#include <cwctype>
#include <cctype>
#include <atomic>
#include <cstring>
#include <mmsystem.h>
#include "../hdr/offsets.h"
#include "../hdr/hax.h"
#include "../hdr/config.h"
#include "../hdr/globals.h"
#include "../hdr/il2cpp.h"
#include "../hdr/toasts.h"

#pragma comment(lib, "winmm.lib")


//#define DEBUG

namespace
{
    enum class ModuleId : uint32_t
    {
        AimAssist = 0,
        AutoShoot,
        Triggerbot,
        FastFireRate,
        NoSpread,
        FastBullets,
        DamageBoost,
        MultiBullet,
        FovAdjust,
        SwearBypass,
        Count
    };

    std::atomic_uint32_t gModuleFailureMask{ 0 };
    std::atomic<ULONGLONG> g_fdLastToggleMs{ 0 };

    void DisableModule(bool& enabled, ModuleId id, const char* name, const char* tag, const char* reason)
    {
        if (!enabled)
            return;

        const uint32_t bit = 1u << static_cast<uint32_t>(id);
        // Clear the previous report when a user manually re-enables a module,
        // so a later independent failure is visible again.
        gModuleFailureMask.fetch_and(~bit, std::memory_order_acq_rel);
        enabled = false;
        const uint32_t previous = gModuleFailureMask.fetch_or(bit, std::memory_order_acq_rel);
        if ((previous & bit) != 0)
            return;

        char message[256]{};
        std::snprintf(message, sizeof(message), "%s [%s] disabled: %s", name, tag, reason);
        OutputDebugStringA(message);
        OutputDebugStringA("\n");
        Toasts::Push(Toasts::Type::Error, "FAILURE", message, 5.0f);
    }

    bool IsFiniteVector(const Vector3& value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }

    bool IsFilterDisableCommand(System_String_o* value)
    {
        if (!value || value->fields._stringLength < 3)
            return false;

        const auto* chars = &value->fields._firstChar;
        int32_t begin = 0;
        int32_t end = value->fields._stringLength;
        while (begin < end && iswspace(chars[begin]))
            ++begin;
        while (end > begin && iswspace(chars[end - 1]))
            --end;

        return end - begin == 3 && chars[begin] == L'/' &&
            (chars[begin + 1] == L'f' || chars[begin + 1] == L'F') &&
            (chars[begin + 2] == L'd' || chars[begin + 2] == L'D');
    }

    bool ToggleFilterDisableCommand(System_String_o* value)
    {
        if (!IsFilterDisableCommand(value))
            return false;

        const ULONGLONG now = GetTickCount64();
        const ULONGLONG previous = g_fdLastToggleMs.load(std::memory_order_acquire);
        if (previous == 0 || now - previous > 500)
        {
            g_fdLastToggleMs.store(now, std::memory_order_release);
            Config::swear_bypass = !Config::swear_bypass;
            Toasts::Push(
                Config::swear_bypass ? Toasts::Type::Success : Toasts::Type::Info,
                "Swear Bypass [SS]",
                Config::swear_bypass ? "Enabled via /fd" : "Disabled via /fd",
                3.0f);
        }
        return true;
    }

    bool LooksLikeAdminName(const char* name)
    {
        if (!name || !name[0])
            return false;

        char lowered[64]{};
        std::snprintf(lowered, sizeof(lowered), "%s", name);
        for (char* cursor = lowered; *cursor; ++cursor)
            *cursor = static_cast<char>(std::tolower(static_cast<unsigned char>(*cursor)));

        return std::strstr(lowered, "admin") != nullptr ||
            std::strstr(lowered, "moderator") != nullptr ||
            std::strstr(lowered, "developer") != nullptr ||
            std::strstr(lowered, "dev_") != nullptr ||
            std::strstr(lowered, "_dev") != nullptr ||
            std::strcmp(lowered, "mod") == 0 ||
            std::strcmp(lowered, "owner") == 0;
    }

    void PlayHitmarkerSound()
    {
        const char* path = Config::hitmarker_sound_path;
        if (!path[0])
        {
            MessageBeep(MB_OK);
            return;
        }

        const size_t length = std::strlen(path);
        const bool ogg = length >= 4 && _stricmp(path + length - 4, ".ogg") == 0;
        if (ogg || std::strchr(path, '"'))
        {
            // Windows MCI has no built-in OGG decoder. Keep the safe default.
            MessageBeep(MB_OK);
            return;
        }

        char command[640]{};
        mciSendStringA("close hp_hitmarker", nullptr, 0, nullptr);
        std::snprintf(command, sizeof(command), "open \"%s\" alias hp_hitmarker", path);
        if (mciSendStringA(command, nullptr, 0, nullptr) != 0)
        {
            MessageBeep(MB_OK);
            return;
        }

        mciSendStringA("set hp_hitmarker time format milliseconds", nullptr, 0, nullptr);
        std::snprintf(command, sizeof(command), "play hp_hitmarker from 0 to %d", Config::hitmarker_sound_duration_ms);
        if (mciSendStringA(command, nullptr, 0, nullptr) != 0)
            MessageBeep(MB_OK);
    }

    bool IsGameFocused()
    {
        return Globals::Gui::window && GetForegroundWindow() == Globals::Gui::window;
    }

    bool IsKnifeWeapon(Firearms_o* weapon)
    {
        if (!weapon)
            return false;

        __try
        {
            const char* className = weapon->klass && weapon->klass->_1.name ? weapon->klass->_1.name : nullptr;
            if (!className)
                return false;

            return _stricmp(className, "Knife") == 0 ||
                std::strstr(className, "Knife") != nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    bool InitRainbowInterop();
    bool SetTransformPositionSafe(UnityEngine_Transform_o* transform, const MethodInfo* setter,
        float x, float y, float z);
    UnityEngine_Camera_o* GetMainCameraSafe(const MethodInfo* getter);
    struct Il2CppException;
    using il2cpp_runtime_invoke_t = Il2CppObject* (*)(const MethodInfo*, void*, void**, Il2CppException**);
    il2cpp_runtime_invoke_t g_runtimeInvoke{};
    const MethodInfo* g_getText{};

    void PollFireModeSwitch()
    {
        if (!IsGameFocused() || (GetAsyncKeyState(VK_MBUTTON) & 1) == 0)
            return;

        // Cycle: normal -> full auto -> semi-auto -> normal. Normalize both
        // settings so the two mutually exclusive modes cannot be active at
        // the same time after a menu change.
        if (!Config::full_auto && !Config::semi_auto)
        {
            Config::full_auto = true;
            Toasts::Push(Toasts::Type::Info, "Fire Mode", "Full auto", 2.0f);
        }
        else if (Config::full_auto)
        {
            Config::full_auto = false;
            Config::semi_auto = true;
            Toasts::Push(Toasts::Type::Info, "Fire Mode", "Semi-auto", 2.0f);
        }
        else
        {
            Config::semi_auto = false;
            Toasts::Push(Toasts::Type::Info, "Fire Mode", "Normal", 2.0f);
        }
    }

    bool PollChatInputState()
    {
        static bool chatInputOpen = false;
        if (!IsGameFocused())
        {
            chatInputOpen = false;
            return false;
        }

        if ((GetAsyncKeyState(VK_RETURN) & 1) != 0)
            chatInputOpen = !chatInputOpen;
        if ((GetAsyncKeyState(VK_ESCAPE) & 1) != 0)
            chatInputOpen = false;
        return chatInputOpen;
    }

    bool ReadPlayerName(Multiplayer_Client_ClientPlayer_o* player, char* output, size_t capacity)
    {
        if (!output || capacity == 0)
            return false;
        output[0] = '\0';

        __try
        {
            if (!player)
                return false;
            const bool isLocal = *reinterpret_cast<const bool*>(
                reinterpret_cast<uintptr_t>(player) + 0x3A);

            // Current ClientPlayer no longer exposes Username. The visible
            // name is stored by the TMP label at +0x68, so read its text
            // property through IL2CPP metadata instead of using a stale field
            // offset. This works for both local and remote players.
            if (InitRainbowInterop() && g_getText && g_runtimeInvoke)
            {
                void* nameText = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(player) + 0x68);
                if (nameText)
                {
                    Il2CppException* exception = nullptr;
                    auto* value = reinterpret_cast<System_String_o*>(
                        g_runtimeInvoke(g_getText, nameText, nullptr, &exception));
                    if (!exception && value && value->fields._stringLength > 0)
                    {
                        const auto length = static_cast<size_t>(value->fields._stringLength);
                        const auto copyLength = (std::min)(length, capacity - 1);
                        const auto* chars = reinterpret_cast<const char16_t*>(
                            &value->fields._firstChar);
                        size_t written = 0;
                        for (; written < copyLength; ++written)
                        {
                            const char16_t ch = chars[written];
                            output[written] = ch < 0x80 ? static_cast<char>(ch) : '?';
                        }
                        output[written] = '\0';
                        if (output[0])
                            return true;
                    }
                }
            }

            if (isLocal && Config::custom_name[0])
                std::snprintf(output, capacity, "%s", Config::custom_name);
            else
                std::snprintf(output, capacity, "%s", isLocal ? "Local" : "Unknown");
            return output[0] != '\0';
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            output[0] = '\0';
            return false;
        }
    }

    bool ReadPlayerPosition(Multiplayer_Client_ClientPlayer_o* player, Vector3& position)
    {
        __try
        {
            if (!player || !Globals::Hax::oTransform || !Globals::Hax::oPosition)
                return false;
            const auto transform = Globals::Hax::oTransform(player);
            if (!transform)
                return false;
            position = Globals::Hax::oPosition(reinterpret_cast<void*>(transform));
            return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    void ApplyCatAim(Firearms_o* firearms, const Vector3& target)
    {
        __try
        {
            if (!firearms)
                return;
            // Only update the target point. The game's own input/update path
            // remains responsible for aiming and firing state transitions.
            firearms->fields.aimPos.fields.x = target.x;
            firearms->fields.aimPos.fields.y = target.y;
            firearms->fields.aimPos.fields.z = target.z;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    using il2cpp_domain_get_t = void* (*)();
    using il2cpp_domain_assembly_open_t = const void* (*)(void*, const char*);
    using il2cpp_assembly_get_image_t = const void* (*)(const void*);
    using il2cpp_class_from_name_t = Il2CppClass* (*)(const void*, const char*, const char*);
    using il2cpp_class_get_method_from_name_t = const MethodInfo* (*)(Il2CppClass*, const char*, int);
    using il2cpp_type_get_object_t = Il2CppObject* (*)(const Il2CppType*);
    using tMaterialColor = void(__fastcall*)(UnityEngine_Material_o*, UnityEngine_Color_o, const MethodInfo*);

    il2cpp_domain_get_t g_domainGet{};
    il2cpp_domain_assembly_open_t g_assemblyOpen{};
    il2cpp_assembly_get_image_t g_assemblyGetImage{};
    il2cpp_class_from_name_t g_classFromName{};
    il2cpp_class_get_method_from_name_t g_methodFromName{};
    il2cpp_type_get_object_t g_typeGetObject{};
    tMaterialColor g_materialColor{};
    using il2cpp_string_new_t = System_String_o* (*)(const char*);
    il2cpp_string_new_t g_stringNew{};
    Il2CppClass* g_chatClass{};

    System_String_o* NewManagedString(const char* value)
    {
        if (!g_stringNew)
        {
            HMODULE gameAssembly = GetModuleHandleA("GameAssembly.dll");
            if (gameAssembly)
                g_stringNew = reinterpret_cast<il2cpp_string_new_t>(GetProcAddress(gameAssembly, "il2cpp_string_new"));
        }
        return g_stringNew ? g_stringNew(value ? value : "") : nullptr;
    }

    void SyncSwearList(Chat_o* chat)
    {
        static System_Collections_Generic_List_string__o* cachedList = nullptr;
        static int32_t cachedSize = 0;

        __try
        {
            auto* list = chat ? chat->fields.swear : nullptr;
            if (!list)
                return;

            if (Config::swear_bypass)
            {
                if (cachedList != list)
                {
                    cachedList = list;
                    cachedSize = list->fields._size;
                }
                list->fields._size = 0;
            }
            else if (cachedList == list)
            {
                list->fields._size = cachedSize;
                cachedList = nullptr;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            cachedList = nullptr;
        }
    }

    const MethodInfo* g_getGameObject{};
    const MethodInfo* g_getComponentsInChildren{};
    const MethodInfo* g_getMaterial{};
    const MethodInfo* g_getMainCamera{};
    const MethodInfo* g_setFieldOfView{};
    const MethodInfo* g_worldToScreen1{};
    const MethodInfo* g_screenPointToRay{};
    const MethodInfo* g_physicsRaycast{};
    const MethodInfo* g_changeNoClip{};
    int g_changeNoClipArgs = 0;
    bool g_noClipEnabled = false;
    const MethodInfo* g_setFog{};
    const MethodInfo* g_setAmbientLight{};
    const MethodInfo* g_setAmbientIntensity{};
    const MethodInfo* g_setAmbientMode{};
    const MethodInfo* g_setLightmaps{};
    UnityEngine_Component_array* g_weaponRenderers{};
    UnityEngine_Transform_o* g_cachedWeapon{};
    WeaponManager_StaticFields* g_weaponManagerStatics{};

    static const MethodInfo* ResolveNoClipMethod()
    {
        if (g_changeNoClip)
            return g_changeNoClip;
        if (!g_assemblyOpen || !g_assemblyGetImage || !g_classFromName || !g_methodFromName)
            return nullptr;

        void* domain = g_domainGet ? g_domainGet() : nullptr;
        const void* assembly = domain ? g_assemblyOpen(domain, "Assembly-CSharp") : nullptr;
        const void* image = assembly ? g_assemblyGetImage(assembly) : nullptr;
        if (!image)
            return nullptr;

        const char* namespaces[] = { "", "Player", "Multiplayer", "Movement" };
        const char* names[] = {
            "ChangeNoClip", "changeNoClip", "ToggleNoClip", "NoClip",
            "SetNoClip", "set_noClip", "SetNoclip", "set_noclip"
        };
        for (const char* nameSpace : namespaces)
        {
            Il2CppClass* movement = g_classFromName(image, nameSpace, "PlayerMovement");
            if (!movement)
                continue;
            for (const char* name : names)
            {
                // The game’s toggle is normally parameterless. Trying one
                // argument as well accommodates builds exposing SetNoClip(bool).
                g_changeNoClip = g_methodFromName(movement, name, 0);
                g_changeNoClipArgs = 0;
                if (!g_changeNoClip)
                {
                    g_changeNoClip = g_methodFromName(movement, name, 1);
                    g_changeNoClipArgs = 1;
                }
                if (g_changeNoClip)
                    return g_changeNoClip;
            }
        }
        return nullptr;
    }
    bool g_lastMonkeyMode = false;

    UnityEngine_Color_o RainbowColor(float hue)
    {
        const float h = std::fmod(std::fmax(hue, 0.f), 1.f) * 6.f;
        const float x = 1.f - std::fabs(std::fmod(h, 2.f) - 1.f);
        UnityEngine_Color_o color{};
        color.fields.a = 1.f;
        if (h < 1.f) { color.fields.r = 1.f; color.fields.g = x; }
        else if (h < 2.f) { color.fields.r = x; color.fields.g = 1.f; }
        else if (h < 3.f) { color.fields.g = 1.f; color.fields.b = x; }
        else if (h < 4.f) { color.fields.g = x; color.fields.b = 1.f; }
        else if (h < 5.f) { color.fields.r = x; color.fields.b = 1.f; }
        else { color.fields.r = 1.f; color.fields.b = x; }
        return color;
    }

    bool InitRainbowInterop()
    {
        if (g_getGameObject && g_getComponentsInChildren && g_getMaterial && g_getText && g_materialColor)
            return true;

        HMODULE gameAssembly = GetModuleHandleA("GameAssembly.dll");
        if (!gameAssembly)
            return false;

        g_domainGet = reinterpret_cast<il2cpp_domain_get_t>(GetProcAddress(gameAssembly, "il2cpp_domain_get"));
        g_assemblyOpen = reinterpret_cast<il2cpp_domain_assembly_open_t>(GetProcAddress(gameAssembly, "il2cpp_domain_assembly_open"));
        g_assemblyGetImage = reinterpret_cast<il2cpp_assembly_get_image_t>(GetProcAddress(gameAssembly, "il2cpp_assembly_get_image"));
        g_classFromName = reinterpret_cast<il2cpp_class_from_name_t>(GetProcAddress(gameAssembly, "il2cpp_class_from_name"));
        g_methodFromName = reinterpret_cast<il2cpp_class_get_method_from_name_t>(GetProcAddress(gameAssembly, "il2cpp_class_get_method_from_name"));
        g_typeGetObject = reinterpret_cast<il2cpp_type_get_object_t>(GetProcAddress(gameAssembly, "il2cpp_type_get_object"));
        g_runtimeInvoke = reinterpret_cast<il2cpp_runtime_invoke_t>(GetProcAddress(gameAssembly, "il2cpp_runtime_invoke"));
        if (!g_domainGet || !g_assemblyOpen || !g_assemblyGetImage || !g_classFromName ||
            !g_methodFromName || !g_typeGetObject || !g_runtimeInvoke)
        {
            g_runtimeInvoke = nullptr;
            return false;
        }

        void* domain = g_domainGet();
        const void* assembly = g_assemblyOpen(domain, "UnityEngine.CoreModule");
        if (!assembly)
            assembly = g_assemblyOpen(domain, "UnityEngine.CoreModule.dll");
        if (!assembly)
            assembly = g_assemblyOpen(domain, "UnityEngine");
        if (!assembly)
            return false;

        const void* image = g_assemblyGetImage(assembly);
        Il2CppClass* component = g_classFromName(image, "UnityEngine", "Component");
        Il2CppClass* gameObject = g_classFromName(image, "UnityEngine", "GameObject");
        Il2CppClass* renderer = g_classFromName(image, "UnityEngine", "Renderer");
        if (!component || !gameObject || !renderer)
            return false;

        g_getGameObject = g_methodFromName(component, "get_gameObject", 0);
        g_getComponentsInChildren = g_methodFromName(gameObject, "GetComponentsInChildren", 2);
        g_getMaterial = g_methodFromName(renderer, "get_material", 0);

        const void* textAssembly = g_assemblyOpen(domain, "Unity.TextMeshPro");
        if (!textAssembly)
            textAssembly = g_assemblyOpen(domain, "Unity.TextMeshPro.dll");
        if (textAssembly)
        {
            const void* textImage = g_assemblyGetImage(textAssembly);
            if (Il2CppClass* tmpText = textImage ? g_classFromName(textImage, "TMPro", "TMP_Text") : nullptr)
                g_getText = g_methodFromName(tmpText, "get_text", 0);
        }
        if (Il2CppClass* cameraClass = g_classFromName(image, "UnityEngine", "Camera"))
        {
            g_getMainCamera = g_methodFromName(cameraClass, "get_main", 0);
            g_setFieldOfView = g_methodFromName(cameraClass, "set_fieldOfView", 1);
            g_worldToScreen1 = g_methodFromName(cameraClass, "WorldToScreenPoint", 1);
            g_screenPointToRay = g_methodFromName(cameraClass, "ScreenPointToRay", 1);
        }
        if (Il2CppClass* physicsClass = g_classFromName(image, "UnityEngine", "Physics"))
            g_physicsRaycast = g_methodFromName(physicsClass, "Raycast", 3);
        if (!g_getGameObject || !g_getComponentsInChildren || !g_getMaterial)
        {
            g_getGameObject = nullptr;
            g_getComponentsInChildren = nullptr;
            g_getMaterial = nullptr;
            return false;
        }

        Il2CppClass* renderSettings = g_classFromName(image, "UnityEngine", "RenderSettings");
        if (renderSettings)
        {
            g_setFog = g_methodFromName(renderSettings, "set_fog", 1);
            g_setAmbientLight = g_methodFromName(renderSettings, "set_ambientLight", 1);
            g_setAmbientIntensity = g_methodFromName(renderSettings, "set_ambientIntensity", 1);
            g_setAmbientMode = g_methodFromName(renderSettings, "set_ambientMode", 1);
        }

        Il2CppClass* lightmapSettings = g_classFromName(image, "UnityEngine", "LightmapSettings");
        if (lightmapSettings)
            g_setLightmaps = g_methodFromName(lightmapSettings, "set_lightmaps", 1);

        g_materialColor = reinterpret_cast<tMaterialColor>(Globals::Hax::gameAssembly + 0x37F4D0);

        const void* gameAssemblyImage = g_assemblyGetImage(g_assemblyOpen(domain, "Assembly-CSharp"));
        if (gameAssemblyImage)
        {
        ResolveNoClipMethod();
        }
        Il2CppClass* weaponManager = gameAssemblyImage
            ? g_classFromName(gameAssemblyImage, "Weapon", "WeaponManager")
            : nullptr;
        g_weaponManagerStatics = weaponManager
            ? reinterpret_cast<WeaponManager_StaticFields*>(weaponManager->static_fields)
            : nullptr;
        return true;
    }

    bool SendCatChat()
    {
        HMODULE gameAssembly = GetModuleHandleA("GameAssembly.dll");
        if (!gameAssembly)
            return false;

        // Prefer the confirmed in-game path. The short pause lets Unity's
        // chat input receive focus before the Unicode text events arrive.
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = VK_RETURN;
        if (SendInput(1, &input, sizeof(input)) != 1)
            return false;
        input.ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(1, &input, sizeof(input));
        Sleep(30);

        for (const wchar_t character : std::wstring(L"meow"))
        {
            input = {};
            input.type = INPUT_KEYBOARD;
            input.ki.wScan = character;
            input.ki.dwFlags = KEYEVENTF_UNICODE;
            SendInput(1, &input, sizeof(input));
            input.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
            SendInput(1, &input, sizeof(input));
        }

        input = {};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = VK_RETURN;
        SendInput(1, &input, sizeof(input));
        input.ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(1, &input, sizeof(input));
        return true;

        // Cat Mode can be enabled without Monkey Mode, so initialize only the
        // small IL2CPP metadata surface needed for Chat here as well.
        if (!g_domainGet)
        {
            g_domainGet = reinterpret_cast<il2cpp_domain_get_t>(GetProcAddress(gameAssembly, "il2cpp_domain_get"));
            g_assemblyOpen = reinterpret_cast<il2cpp_domain_assembly_open_t>(GetProcAddress(gameAssembly, "il2cpp_domain_assembly_open"));
            g_assemblyGetImage = reinterpret_cast<il2cpp_assembly_get_image_t>(GetProcAddress(gameAssembly, "il2cpp_assembly_get_image"));
            g_classFromName = reinterpret_cast<il2cpp_class_from_name_t>(GetProcAddress(gameAssembly, "il2cpp_class_from_name"));
        }

        if (!g_stringNew)
            g_stringNew = reinterpret_cast<il2cpp_string_new_t>(GetProcAddress(gameAssembly, "il2cpp_string_new"));

        if (Globals::Hax::oAddChat && g_stringNew && !g_chatClass && g_domainGet && g_assemblyOpen && g_assemblyGetImage && g_classFromName)
        {
            void* domain = g_domainGet();
            const void* assembly = g_assemblyOpen(domain, "Assembly-CSharp");
            if (assembly)
            {
                const void* image = g_assemblyGetImage(assembly);
                g_chatClass = g_classFromName(image, "", "Chat");
                if (!g_chatClass)
                    g_chatClass = g_classFromName(image, "Multiplayer", "Chat");
            }
        }

        if (Globals::Hax::oAddChat && g_stringNew && g_chatClass)
        {
            auto chatStatics = reinterpret_cast<Chat_c*>(g_chatClass)->static_fields;
            if (chatStatics && chatStatics->Instance)
            {
                auto message = g_stringNew("meow");
                if (message)
                {
                    auto* player = Globals::Hax::localPlayer;
                    Globals::Hax::oAddChat(chatStatics->Instance, message,
                        player->fields._SteamId_k__BackingField,
                        player->fields._Id_k__BackingField,
                        nullptr);
                    return true;
                }
            }
        }

        // Fallback for builds where Chat is not exposed through the expected
        // IL2CPP namespace: use the same Enter -> text -> Enter path as a user.
        return false;
    }

    std::atomic_bool g_catChatStop{ false };
    std::atomic_bool g_catChatStarted{ false };
    HANDLE g_catChatThread{};

    DWORD WINAPI CatChatThreadProc(void*)
    {
        ULONGLONG nextChat = 0;
        while (!g_catChatStop.load(std::memory_order_acquire))
        {
            const ULONGLONG now = GetTickCount64();
            if (Config::cat_mode && now >= nextChat && SendCatChat())
                nextChat = now + static_cast<ULONGLONG>(fmaxf(1.f, Config::Values::cat_interval) * 1000.f);
            Sleep(100);
        }
        return 0;
    }

    void EnsureCatChatWorker()
    {
        if (!g_catChatStarted.exchange(true, std::memory_order_acq_rel))
        {
            g_catChatStop.store(false, std::memory_order_release);
            g_catChatThread = CreateThread(nullptr, 0, CatChatThreadProc, nullptr, 0, nullptr);
            if (!g_catChatThread)
                g_catChatStarted.store(false, std::memory_order_release);
        }
    }

    void ShutdownCatChatWorkerImpl()
    {
        g_catChatStop.store(true, std::memory_order_release);
        if (g_catChatThread)
        {
            WaitForSingleObject(g_catChatThread, 1500);
            CloseHandle(g_catChatThread);
            g_catChatThread = nullptr;
        }
        g_catChatStarted.store(false, std::memory_order_release);
    }

    void UpdateFullbright()
    {
        if (!g_runtimeInvoke || !g_setFog || !g_setAmbientLight || !g_setAmbientIntensity)
            return;

        // These setters are static Unity APIs.  Apply them only when the toggle
        // changes; repeatedly invoking RenderSettings and LightmapSettings from
        // the weapon Update hook can race Unity's render-thread state and crash.
        static bool applied = false;
        static bool lastEnabled = false;
        if (applied && lastEnabled == Config::fullbright)
            return;
        applied = true;
        lastEnabled = Config::fullbright;

        bool fogEnabled = !Config::fullbright;
        void* fogArgs[] = { &fogEnabled };
        g_runtimeInvoke(g_setFog, nullptr, fogArgs, nullptr);

        UnityEngine_Color_o ambient{};
        if (Config::fullbright)
        {
            ambient.fields.r = ambient.fields.g = ambient.fields.b = ambient.fields.a = 1.f;
        }
        else
        {
            ambient.fields.r = ambient.fields.g = ambient.fields.b = 0.5f;
            ambient.fields.a = 1.f;
        }
        void* lightArgs[] = { &ambient };
        g_runtimeInvoke(g_setAmbientLight, nullptr, lightArgs, nullptr);

        float intensity = Config::fullbright ? 2.5f : 1.f;
        void* intensityArgs[] = { &intensity };
        g_runtimeInvoke(g_setAmbientIntensity, nullptr, intensityArgs, nullptr);

        // Do not pass a null LightmapData[] to LightmapSettings.set_lightmaps:
        // Unity versions used by this game dereference the array during the
        // setter and terminate the process.  Fog plus white ambient lighting is
        // the safe fullbright path; baked lightmaps remain untouched.
    }

    void UpdateRainbowGun(Firearms_o* firearms)
    {
        auto weapon = firearms
            ? *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(firearms) + 0x30)
            : nullptr;
        if (!Config::monkey_mode || !firearms || !weapon || !InitRainbowInterop())
        {
            g_lastMonkeyMode = false;
            g_weaponRenderers = nullptr;
            g_cachedWeapon = nullptr;
            return;
        }

        if (g_cachedWeapon != weapon)
        {
            void* gameObjectResult = g_runtimeInvoke(g_getGameObject, weapon, nullptr, nullptr);
            auto gameObject = reinterpret_cast<UnityEngine_GameObject_o*>(gameObjectResult);
            if (!gameObject || !g_typeGetObject)
                return;

            // The Renderer type object is obtained from the method's declaring image.
            void* domain = g_domainGet();
            const void* assembly = g_assemblyOpen(domain, "UnityEngine.CoreModule");
            const void* image = assembly ? g_assemblyGetImage(assembly) : nullptr;
            Il2CppClass* rendererClass = image ? g_classFromName(image, "UnityEngine", "Renderer") : nullptr;
            if (!rendererClass)
                return;

            void* typeArgs[] = { g_typeGetObject(&rendererClass->_1.this_arg) };
            g_weaponRenderers = reinterpret_cast<UnityEngine_Component_array*>(g_runtimeInvoke(
                g_getComponentsInChildren, gameObject, typeArgs, nullptr));
            g_cachedWeapon = reinterpret_cast<UnityEngine_Transform_o*>(weapon);
        }

        if (!g_weaponRenderers)
            return;

        const float hue = std::fmod(static_cast<float>(GetTickCount64()) * 0.0015f, 1.f);
        const UnityEngine_Color_o rainbow = RainbowColor(hue);
        for (il2cpp_array_size_t i = 0; i < g_weaponRenderers->max_length; ++i)
        {
            if (!g_weaponRenderers->m_Items[i]) continue;
            auto material = reinterpret_cast<UnityEngine_Material_o*>(g_runtimeInvoke(
                g_getMaterial, g_weaponRenderers->m_Items[i], nullptr, nullptr));
            if (material) g_materialColor(material, rainbow, nullptr);
        }
        g_lastMonkeyMode = true;
    }

    void UpdateAllRainbowGuns()
    {
        if (!g_weaponManagerStatics)
            return;

        Firearms_o* guns[] = {
            g_weaponManagerStatics->Instance ? g_weaponManagerStatics->Instance->fields.mainWeapon : nullptr,
            g_weaponManagerStatics->Instance ? g_weaponManagerStatics->Instance->fields.secondaryWeapon : nullptr,
            g_weaponManagerStatics->Instance ? g_weaponManagerStatics->Instance->fields.thirdWeapon : nullptr,
            g_weaponManagerStatics->Instance ? g_weaponManagerStatics->Instance->fields.specialWeapon : nullptr
        };

        for (Firearms_o* gun : guns)
            if (gun)
                UpdateRainbowGun(gun);
    }

    std::atomic<ULONGLONG> gMaceSmashUntilMs{ 0 };
    std::atomic<ULONGLONG> gMaceNextSmashMs{ 0 };
    std::mutex gMaceTargetMutex;
    Vector3 gMaceSmashTarget{};

    bool FindMaceStompTarget(Vector3& outPos, char* outName, size_t nameCap)
    {
        Vector3 localPos{};
        if (!ReadPlayerPosition(Globals::Hax::localPlayer, localPos))
            return false;

        float bestDistSq = 3.4f * 3.4f;
        bool found = false;
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        for (const auto& snapshot : Globals::Hax::playerSnapshots)
        {
            if (snapshot.isLocal || snapshot.player == Globals::Hax::localPlayer || !snapshot.hasPosition || snapshot.isDead)
                continue;

            const float dx = snapshot.position.x - localPos.x;
            const float dz = snapshot.position.z - localPos.z;
            const float horizSq = dx * dx + dz * dz;
            const float dy = localPos.y - snapshot.position.y;
            if (horizSq <= bestDistSq && dy >= -0.6f && dy <= 3.4f)
            {
                bestDistSq = horizSq;
                outPos = snapshot.position;
                if (outName && nameCap > 0)
                    std::snprintf(outName, nameCap, "%s", snapshot.name[0] ? snapshot.name : "Player");
                found = true;
            }
        }
        return found;
    }

    bool TryWorldToScreen(const Vector3& pos, UnityEngine_Vector3_o& outScreen);

    bool FindNearestAimTarget(Vector3& target)
    {
        Vector3 localPosition{};
        if (!ReadPlayerPosition(Globals::Hax::localPlayer, localPosition))
            return false;

        RECT rect{};
        const bool haveViewport = Globals::Gui::window && GetClientRect(Globals::Gui::window, &rect);
        const float centerX = haveViewport ? (static_cast<float>(rect.right) - rect.left) * 0.5f : 0.f;
        const float centerY = haveViewport ? (static_cast<float>(rect.bottom) - rect.top) * 0.5f : 0.f;
        float bestScore = 1.0e30f;
        bool found = false;
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        for (const auto& snapshot : Globals::Hax::playerSnapshots)
        {
            if (snapshot.player == Globals::Hax::localPlayer || !snapshot.hasPosition || snapshot.isDead)
                continue;

            const float dx = snapshot.position.x - localPosition.x;
            const float dy = snapshot.position.y - localPosition.y;
            const float dz = snapshot.position.z - localPosition.z;
            const float distance = dx * dx + dy * dy + dz * dz;
            if (distance > Config::Values::aim_range * Config::Values::aim_range)
                continue;

            float score = distance;
            Vector3 aimPoint = snapshot.position;
            aimPoint.y += 1.15f;
            UnityEngine_Vector3_o screen{};
            if (haveViewport && TryWorldToScreen(aimPoint, screen) && screen.fields.z > 0.05f)
            {
                const float sx = screen.fields.x - centerX;
                const float sy = (static_cast<float>(rect.bottom) - screen.fields.y) - centerY;
                score = sx * sx + sy * sy;
            }

            if (score < bestScore)
            {
                bestScore = score;
                target = aimPoint;
                found = true;
            }
        }
        return found;
    }

    bool UnboxVector3(Il2CppObject* value, UnityEngine_Vector3_o& output)
    {
        if (!value)
            return false;

        __try
        {
            std::memcpy(&output,
                reinterpret_cast<const unsigned char*>(value) + sizeof(Il2CppObject),
                sizeof(output));
            return std::isfinite(output.fields.x) &&
                std::isfinite(output.fields.y) &&
                std::isfinite(output.fields.z);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    bool TryWorldToScreen(const Vector3& pos, UnityEngine_Vector3_o& outScreen)
    {
        __try
        {
            UnityEngine_Camera_o* cam = g_getMainCamera ? GetMainCameraSafe(g_getMainCamera) : nullptr;
            if (!cam && Globals::Hax::oCurrent)
                cam = Globals::Hax::oCurrent();
            if (!cam)
                cam = Globals::Hax::camera;
            if (!cam)
                return false;
            UnityEngine_Vector3_o worldPos{};
            worldPos.fields.x = pos.x;
            worldPos.fields.y = pos.y;
            worldPos.fields.z = pos.z;

            if (InitRainbowInterop() && g_worldToScreen1 && g_runtimeInvoke)
            {
                void* args[] = { &worldPos };
                Il2CppException* exception = nullptr;
                auto* boxed = g_runtimeInvoke(g_worldToScreen1, cam, args, &exception);
                if (!exception && UnboxVector3(boxed, outScreen))
                    return true;
            }

            if (!Globals::Hax::oWorldToScreenPoint)
                return false;
            outScreen = Globals::Hax::oWorldToScreenPoint(cam, worldPos, 0);
            return std::isfinite(outScreen.fields.x) && std::isfinite(outScreen.fields.y) && std::isfinite(outScreen.fields.z);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    bool FindCrosshairTarget(float radiusPx)
    {
        if (!Globals::Hax::oWorldToScreenPoint || !Globals::Gui::window)
            return false;

        RECT rect{};
        if (!GetClientRect(Globals::Gui::window, &rect))
            return false;

        const float width = static_cast<float>(rect.right - rect.left);
        const float height = static_cast<float>(rect.bottom - rect.top);
        if (width <= 1.f || height <= 1.f)
            return false;

        const float cx = width * 0.5f;
        const float cy = height * 0.5f;
        const float rSq = radiusPx * radiusPx;

        std::vector<Globals::PlayerSnapshot> snapshots;
        {
            std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
            snapshots = Globals::Hax::playerSnapshots;
        }

        const float yOffsets[] = { 0.35f, 0.95f, 1.50f };
        for (const auto& snapshot : snapshots)
        {
            if (snapshot.isLocal || snapshot.player == Globals::Hax::localPlayer || !snapshot.hasPosition || snapshot.isDead)
                continue;

            for (float yOff : yOffsets)
            {
                Vector3 sample = snapshot.position;
                sample.y += yOff;
                UnityEngine_Vector3_o screen{};
                if (!TryWorldToScreen(sample, screen) || screen.fields.z <= 0.05f)
                    continue;

                const float sx = screen.fields.x;
                const float sy = height - screen.fields.y;
                const float dx = sx - cx;
                const float dy = sy - cy;
                if ((dx * dx + dy * dy) <= rSq)
                    return true;
            }
        }
        return false;
    }

    bool SetTransformPositionSafe(UnityEngine_Transform_o* transform, const MethodInfo* setter,
        float x, float y, float z)
    {
        if (!transform || !setter || !g_runtimeInvoke)
            return false;

        __try
        {
            UnityEngine_Vector3_o position{};
            position.fields.x = x;
            position.fields.y = y;
            position.fields.z = z;
            void* args[] = { &position };
            Il2CppException* exception = nullptr;
            g_runtimeInvoke(setter, transform, args, &exception);
            return exception == nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    UnityEngine_Camera_o* GetMainCameraSafe(const MethodInfo* getter)
    {
        if (!getter || !g_runtimeInvoke)
            return nullptr;

        __try
        {
            Il2CppException* exception = nullptr;
            auto* camera = reinterpret_cast<UnityEngine_Camera_o*>(
                g_runtimeInvoke(getter, nullptr, nullptr, &exception));
            return exception ? nullptr : camera;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return nullptr;
        }
    }

    bool ReadBoxedBool(Il2CppObject* value)
    {
        if (!value)
            return false;

        __try
        {
            return *reinterpret_cast<const bool*>(reinterpret_cast<const unsigned char*>(value) + sizeof(Il2CppObject));
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    bool UnboxRay(Il2CppObject* value, UnityEngine_Ray_o& output)
    {
        if (!value)
            return false;

        __try
        {
            std::memcpy(&output,
                reinterpret_cast<const unsigned char*>(value) + sizeof(Il2CppObject),
                sizeof(output));
            return IsFiniteVector({
                output.fields.m_Origin.fields.x,
                output.fields.m_Origin.fields.y,
                output.fields.m_Origin.fields.z });
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    void PollClickTeleportInternal()
    {
        if (!Config::click_tp || !IsGameFocused() ||
            Globals::Gui::menuOpen.load(std::memory_order_acquire) ||
            PollChatInputState() || (GetAsyncKeyState(VK_RBUTTON) & 1) == 0)
            return;

        if (!InitRainbowInterop() || !g_runtimeInvoke || !g_screenPointToRay ||
            !g_physicsRaycast || !Globals::Hax::localPlayer || !Globals::Hax::oTransform)
            return;

        RECT rect{};
        if (!GetClientRect(Globals::Gui::window, &rect))
            return;

        auto* camera = g_getMainCamera ? GetMainCameraSafe(g_getMainCamera) : Globals::Hax::camera;
        if (!camera)
            return;
        Globals::Hax::camera = camera;

        UnityEngine_Vector3_o screen{};
        screen.fields.x = (static_cast<float>(rect.right) - static_cast<float>(rect.left)) * 0.5f;
        screen.fields.y = (static_cast<float>(rect.bottom) - static_cast<float>(rect.top)) * 0.5f;
        void* screenArgs[] = { &screen };
        Il2CppException* exception = nullptr;
        auto* boxedRay = g_runtimeInvoke(g_screenPointToRay, camera, screenArgs, &exception);
        if (exception)
            return;

        UnityEngine_Ray_o ray{};
        if (!UnboxRay(boxedRay, ray))
            return;

        UnityEngine_RaycastHit_o hit{};
        float maxDistance = 250.f;
        void* raycastArgs[] = { &ray, &hit, &maxDistance };
        exception = nullptr;
        auto* boxedHit = g_runtimeInvoke(g_physicsRaycast, nullptr, raycastArgs, &exception);
        if (exception || !ReadBoxedBool(boxedHit))
            return;

        const auto& point = hit.fields.m_Point.fields;
        const auto& normal = hit.fields.m_Normal.fields;
        Vector3 target{ point.x + normal.x * 0.7f, point.y + normal.y * 0.7f + 0.15f, point.z + normal.z * 0.7f };
        if (!IsFiniteVector(target))
            return;

        auto* playerTransform = reinterpret_cast<UnityEngine_Transform_o*>(Globals::Hax::oTransform(Globals::Hax::localPlayer));
        if (!playerTransform || !playerTransform->klass || !g_methodFromName)
            return;
        const MethodInfo* setter = g_methodFromName(reinterpret_cast<Il2CppClass*>(playerTransform->klass), "set_position", 1);
        if (SetTransformPositionSafe(playerTransform, setter, target.x, target.y, target.z))
            Toasts::Push(Toasts::Type::Accent, "ClickTP", "Teleported to crosshair hit", 1.5f);
    }
}

void ShutdownCatChatWorker()
{
    ShutdownCatChatWorkerImpl();
}

void PollFireModeSwitchFromInput()
{
    PollFireModeSwitch();
}

void PollClickTeleport()
{
    PollClickTeleportInternal();
}

bool WorldToScreenSafe(const Vector3& world, Vector3& outScreen)
{
    UnityEngine_Vector3_o projected{};
    if (!TryWorldToScreen(world, projected) || projected.fields.z <= 0.05f)
        return false;
    outScreen = { projected.fields.x, projected.fields.y, projected.fields.z };
    return IsFiniteVector(outScreen);
}

void ApplyCastingCamera()
{
    if (!Config::casting_mode)
        return;

    static bool previousNext = false;
    static bool previousPrevious = false;
    const bool nextPressed = (GetAsyncKeyState(VK_OEM_6) & 0x8000) != 0;
    const bool previousPressed = (GetAsyncKeyState(VK_OEM_4) & 0x8000) != 0;
    const bool nextEdge = nextPressed && !previousNext;
    const bool previousEdge = previousPressed && !previousPrevious;
    previousNext = nextPressed;
    previousPrevious = previousPressed;

    std::vector<Globals::PlayerSnapshot> players;
    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        for (const auto& snapshot : Globals::Hax::playerSnapshots)
            if (!snapshot.isLocal && !snapshot.isDead && snapshot.hasPosition)
                players.push_back(snapshot);
    }
    if (players.empty())
    {
        Config::casting_target_id = -1;
        return;
    }

    auto selected = std::find_if(players.begin(), players.end(), [](const auto& item) {
        return static_cast<int>(item.id) == Config::casting_target_id;
    });
    int index = selected == players.end() ? 0 : static_cast<int>(selected - players.begin());
    if (nextEdge)
        index = (index + 1) % static_cast<int>(players.size());
    else if (previousEdge)
        index = (index + static_cast<int>(players.size()) - 1) % static_cast<int>(players.size());

    const auto& target = players[static_cast<size_t>(index)];
    if (Config::casting_target_id != static_cast<int>(target.id))
    {
        Config::casting_target_id = static_cast<int>(target.id);
        char message[128]{};
        std::snprintf(message, sizeof(message), "Now spectating ID %u (%s)",
            static_cast<unsigned>(target.id), target.name[0] ? target.name : "Unknown");
        Toasts::Push(Toasts::Type::Accent, "Casting Mode", message, 2.0f);
    }

    if (!InitRainbowInterop() || !Globals::Hax::oTransform || !g_methodFromName || !g_runtimeInvoke)
        return;

    // Camera.main can change when the player respawns or the scene switches.
    // Reacquire it while casting instead of holding a stale Unity object.
    auto* camera = Globals::Hax::camera;
    if (g_getMainCamera)
    {
        if (auto* mainCamera = GetMainCameraSafe(g_getMainCamera))
        {
            camera = mainCamera;
            Globals::Hax::camera = mainCamera;
        }
    }
    auto* cameraTransform = camera
        ? reinterpret_cast<UnityEngine_Transform_o*>(Globals::Hax::oTransform(camera))
        : nullptr;
    if (!cameraTransform || !cameraTransform->klass)
        return;

    const MethodInfo* setPosition = g_methodFromName(reinterpret_cast<Il2CppClass*>(cameraTransform->klass), "set_position", 1);
    if (!setPosition)
        return;

    SetTransformPositionSafe(
        cameraTransform, setPosition,
        target.position.x,
        target.position.y + 1.8f,
        target.position.z - 3.0f);
}

void __stdcall hkReload(Firearms_o* __this, float time, int32_t spinAmount, MethodInfo* method)
{
#ifdef DEBUG
    printf("[+] Firearms.Reload() called!\n");
#endif

    // Knife inherits Firearms, but its reload path does not use the firearm
    // timers below.  Passing it through avoids corrupting knife state with
    // rifle/pistol-only offsets.
    if (IsKnifeWeapon(__this))
        return oReload(__this, time, spinAmount, method);

    auto weaponBytes = reinterpret_cast<unsigned char*>(__this);
    auto stat = *reinterpret_cast<unsigned char**>(weaponBytes + 0x18);
    const bool isSniper = stat && (*reinterpret_cast<int32_t*>(stat + 0x68) == 7);

    if (Config::instant_reload || isSniper)
    {
        // Keep a tiny non-zero duration for Unity animation/state machines;
        // this behaves as effectively instant without getting stuck mid-reload.
        time = 0.01f;
        spinAmount = 0;
        *reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(__this) + 0x170) = 0.01f;
        *reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(__this) + 0xAC) = 100.f;
    }

    return oReload(__this, time, spinAmount, method);
}

void __stdcall hkCreateBullet(Firearms_o* __this, UnityEngine_Vector3_o point, MethodInfo* method)
{
#ifdef DEBUG
    printf("[+] Firearms.CreateBullet() called!\n");
#endif

    if (Config::explosive_bullets)
    {
        Globals::Hax::oCreateExplosiveBullet(__this, point, method);
    }

    return oCreateBullet(__this, point, method);
}

bool __stdcall hkGunHit(Firearms_o* __this, UnityEngine_RaycastHit_o hit, MethodInfo* method)
{
#ifdef DEBUG
    printf("[+] Firearms.Gunhit() called!\n");
#endif
    if (Config::explosive_bullets)
    {
        Globals::Hax::oCreateExplosiveBullet(__this, hit.fields.m_Point, method);
    }

    return oGunHit(__this, hit, method);
}

void __stdcall hkHit(Firearms_o* __this, UnityEngine_RaycastHit_o hit, bool wall, MethodInfo* method)
{
#ifdef DEBUG
    printf("[+] Firearms.Hit() called!\n");
#endif
    if (Config::explosive_melees)
    {
        Globals::Hax::oCreateExplosiveBullet(__this, hit.fields.m_Point, method);
    }

    return oHit(__this, hit, wall, method);
}

bool __stdcall hkCheckMultiplayerGameModeStarted(Multiplayer_NetworkManager_o* __this, MethodInfo* method)
{
#ifdef DEBUG
    printf("[+] Multiplayer.CheckMultiplayerGameModeStarted() called!\n");
#endif

    if (Config::school_shooter)
        return false;

    return oCheckMultiplayerGameModeStarted(__this, method);
}

void __stdcall hkFirearms_Update(Firearms_o* __this, MethodInfo* method)
{
#ifdef DEBUG
    printf("[+] Firearms.Update() called!\n");
#endif

    if (!__this)
    {
        DisableModule(Config::aim_assist, ModuleId::AimAssist, "Aim Assist", "CS", "weapon instance is null");
        DisableModule(Config::auto_shoot, ModuleId::AutoShoot, "Auto Shoot", "CS", "weapon instance is null");
        DisableModule(Config::triggerbot, ModuleId::Triggerbot, "Triggerbot", "CS", "weapon instance is null");
        DisableModule(Config::fast_firerate, ModuleId::FastFireRate, "Fast Firerate", "CS", "weapon instance is null");
        return;
    }

    if (Globals::Gui::menuOpen.load(std::memory_order_acquire))
    {
        if (oFirearms_Update)
            oFirearms_Update(__this, method);
        return;
    }

    // Knife derives from Firearms and therefore reaches this shared Update
    // hook.  Do not apply firearm-only aim, recoil, spread, ammo, or fire-mode
    // writes to it; the game's own Knife.Update must remain authoritative.
    if (IsKnifeWeapon(__this))
    {
        if (oFirearms_Update)
            oFirearms_Update(__this, method);
        return;
    }

    PollFireModeSwitch();

    // Current Firearms offsets from the supplied IL2CPP dump.
    constexpr size_t kFireRate = 0x90;
    constexpr size_t kWaitTimeToAttack = 0x54;
    constexpr size_t kStat = 0x18;
    constexpr size_t kUseGravity = 0x80;
    constexpr size_t kAllowHolding = 0xA8;
    constexpr size_t kSemiAuto = 0xE8;
    constexpr size_t kRecoilX = 0xD8;
    constexpr size_t kRecoilY = 0xDC;
    constexpr size_t kRecoilZ = 0xE0;
    constexpr size_t kForce = 0xE4;
    constexpr size_t kShootBack = 0x174;
    constexpr size_t kBobSpeed = 0x1B4;
    constexpr size_t kSpreadAngle = 0x160;
    constexpr size_t kNormalSpread = 0x164;
    constexpr size_t kRunSpread = 0x168;

    auto bytes = reinterpret_cast<unsigned char*>(__this);
    auto putFloat = [bytes](size_t offset, float value) {
        *reinterpret_cast<float*>(bytes + offset) = value;
    };

    auto stat = *reinterpret_cast<unsigned char**>(bytes + kStat);
    const bool isSniper = stat && (*reinterpret_cast<int32_t*>(stat + 0x68) == 7);

    if (Config::cat_mode && Config::cat_auto_play)
    {
        putFloat(kFireRate, fmaxf(1.f, Config::Values::cat_fire_rate));
        putFloat(kWaitTimeToAttack, 0.f);
        *reinterpret_cast<bool*>(bytes + kAllowHolding) = true;
        *reinterpret_cast<bool*>(bytes + kSemiAuto) = false;

        static ULONGLONG nextCatShot = 0;
        const ULONGLONG now = GetTickCount64();
        if (now >= nextCatShot)
        {
            Globals::PlayerSnapshot target{};
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
                size_t eligible = 0;
                for (const auto& snapshot : Globals::Hax::playerSnapshots)
                {
                    if (snapshot.player != Globals::Hax::localPlayer && snapshot.hasPosition)
                    {
                        ++eligible;
                        if ((GetTickCount64() % eligible) == 0)
                        {
                            target = snapshot;
                            found = true;
                        }
                    }
                }
            }
            if (found)
            {
                ApplyCatAim(__this, target.position);

                INPUT click{};
                click.type = INPUT_MOUSE;
                click.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                SendInput(1, &click, sizeof(click));
                click.mi.dwFlags = MOUSEEVENTF_LEFTUP;
                SendInput(1, &click, sizeof(click));
            }
            nextCatShot = now + 450 + (GetTickCount64() % 1250);
        }
    }

    if (Config::hitmarkers)
    {
        Globals::Hax::hitmarkerUntil.store(GetTickCount64() + 180, std::memory_order_release);
        if (Config::hitmarker_sound)
        {
            PlayHitmarkerSound();
        }
    }

    if (Config::mace_mode && GetTickCount64() <= gMaceSmashUntilMs.load(std::memory_order_acquire))
    {
        Vector3 smashTarget{};
        {
            std::lock_guard<std::mutex> lock(gMaceTargetMutex);
            smashTarget = gMaceSmashTarget;
        }
        ApplyCatAim(__this, smashTarget);
        *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(__this) + 0x15C) = 9999;
        putFloat(kWaitTimeToAttack, 0.f);
        if (IsGameFocused())
        {
            INPUT click{};
            click.type = INPUT_MOUSE;
            click.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            SendInput(1, &click, sizeof(click));
            click.mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(1, &click, sizeof(click));
        }
    }

    // Let the game refresh its weapon state first; otherwise it overwrites
    // the values written by this hook later in the same update.
    if (!oFirearms_Update)
    {
        DisableModule(Config::aim_assist, ModuleId::AimAssist, "Aim Assist", "CS", "Firearms.Update hook is unavailable");
        DisableModule(Config::auto_shoot, ModuleId::AutoShoot, "Auto Shoot", "CS", "Firearms.Update hook is unavailable");
        DisableModule(Config::triggerbot, ModuleId::Triggerbot, "Triggerbot", "CS", "Firearms.Update hook is unavailable");
        return;
    }
    oFirearms_Update(__this, method);

    // Camera.current can be null while the overlay is rendered between
    // Unity camera passes. Keep the active weapon camera as a reliable ESP
    // fallback for that render phase.
    if (Globals::Hax::oCurrent)
        if (auto* currentCamera = Globals::Hax::oCurrent())
            Globals::Hax::camera = currentCamera;

    const bool attackInput = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ||
        (GetAsyncKeyState(VK_LBUTTON) & 0x8000) || Config::auto_shoot;
    if (Config::aim_assist && IsGameFocused() && attackInput)
    {
        Vector3 target{};
        if (FindNearestAimTarget(target))
        {
            const float strength = fmaxf(0.01f, fminf(Config::Values::aim_strength, 1.0f));
            const Vector3 current{
                __this->fields.aimPos.fields.x,
                __this->fields.aimPos.fields.y,
                __this->fields.aimPos.fields.z };
            if (!IsFiniteVector(current) || !IsFiniteVector(target))
            {
                DisableModule(Config::aim_assist, ModuleId::AimAssist, "Aim Assist", "CS", "invalid target coordinates");
            }
            else
            {
            Vector3 assisted{};
            assisted.x = current.x + (target.x - current.x) * strength;
            assisted.y = current.y + (target.y - current.y) * strength;
            assisted.z = current.z + (target.z - current.z) * strength;
                if (IsFiniteVector(assisted))
                    ApplyCatAim(__this, assisted);
                else
                    DisableModule(Config::aim_assist, ModuleId::AimAssist, "Aim Assist", "CS", "aim result is non-finite");
            }
        }
    }

    static bool gTriggerMouseDown = false;
    if (Config::auto_shoot && IsGameFocused())
    {
        Vector3 target{};
        static ULONGLONG nextAutoShot = 0;
        const ULONGLONG now = GetTickCount64();
        if (now >= nextAutoShot && FindNearestAimTarget(target))
        {
            ApplyCatAim(__this, target);
            // Keep firing on the normal input path. Calling a version-sensitive
            // IL2CPP weapon method directly can crash after game updates.
            INPUT click{};
            click.type = INPUT_MOUSE;
            click.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            SendInput(1, &click, sizeof(click));
            click.mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(1, &click, sizeof(click));
            const float rate = fmaxf(1.f, Config::fast_firerate ? Config::Values::firerate : 8.f);
            nextAutoShot = now + static_cast<ULONGLONG>(1000.f / rate);
        }
    }
    else if (Config::triggerbot && IsGameFocused())
    {
        static ULONGLONG nextTriggerShot = 0;
        const ULONGLONG now = GetTickCount64();
        const bool onTarget = FindCrosshairTarget(Config::Values::trigger_radius_px);

        if (gTriggerMouseDown)
        {
            INPUT release{};
            release.type = INPUT_MOUSE;
            release.mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(1, &release, sizeof(release));
            gTriggerMouseDown = false;
        }
        else if (onTarget && now >= nextTriggerShot)
        {
            INPUT press{};
            press.type = INPUT_MOUSE;
            press.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            SendInput(1, &press, sizeof(press));
            gTriggerMouseDown = true;
            const float rate = fmaxf(1.f, Config::fast_firerate ? Config::Values::firerate : 10.f);
            nextTriggerShot = now + static_cast<ULONGLONG>(1000.f / rate);
        }
    }
    else if (gTriggerMouseDown)
    {
        INPUT release{};
        release.type = INPUT_MOUSE;
        release.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &release, sizeof(release));
        gTriggerMouseDown = false;
    }

    const bool visualInteropRequested = Config::monkey_mode || Config::fullbright;
    if (visualInteropRequested && InitRainbowInterop())
    {
        UpdateFullbright();
        // The static WeaponManager list can retain destroyed IL2CPP objects
        // during weapon swaps.  Updating the live Firearms instance avoids
        // dereferencing those stale pointers while keeping the active gun
        // cosmetic stable.
        UpdateRainbowGun(__this);
    }
    else if (Config::monkey_mode)
        UpdateRainbowGun(__this);

    static ULONGLONG bananaNextRandomize = 0;
    static float bananaFireRate = 12.f;
    static float bananaRecoilScale = 0.55f;
    if (Config::banana_mode)
    {
        const ULONGLONG now = GetTickCount64();
        if (now >= bananaNextRandomize)
        {
            const ULONGLONG seed = now ^ (now << 13) ^ (now >> 7);
            bananaFireRate = 6.f + static_cast<float>(seed % 1500) * 0.01f;
            bananaRecoilScale = 0.20f + static_cast<float>((seed >> 8) % 80) * 0.01f;
            bananaNextRandomize = now + 650;
        }
    }

    if (Config::fast_firerate || Config::banana_mode)
    {
        const float requestedRate = Config::banana_mode ? bananaFireRate : Config::Values::firerate;
        if (!std::isfinite(requestedRate) || requestedRate < 1.f || requestedRate > 100.f)
        {
            if (Config::fast_firerate)
                DisableModule(Config::fast_firerate, ModuleId::FastFireRate, "Fast Firerate", "CS", "fire-rate value is invalid");
        }
        else
        {
        putFloat(kFireRate, requestedRate);
        putFloat(kWaitTimeToAttack, 0.f);

        if (stat)
            *reinterpret_cast<float*>(stat + 0x74) = requestedRate;
        }
    }

    if (Config::no_spread)
    {
        putFloat(kSpreadAngle, 0.f);
        putFloat(kNormalSpread, 0.f);
        putFloat(kRunSpread, 0.f);
    }
    // Do not scale the live fields every frame.  Those fields already contain
    // the weapon's current spread, so multiplying them on every Update causes
    // exponential growth and eventually produces Infinity/NaN bullet transforms.
    // The normal game update owns these values when No spread is disabled.

    if (Config::no_weapon_bob)
    {
        // The old offsets overlap renderer/state fields in the current build
        // and can make the held weapon disappear. Leave the state untouched
        // until the current Firearms layout provides verified bob fields.
    }

    if (Config::multi_bullet)
    {
        *reinterpret_cast<int32_t*>(bytes + 0xB8) = (std::max)(1, Config::Values::bullet_count);
    }

    if (Config::damage_boost)
    {
        auto* damage = reinterpret_cast<int32_t*>(bytes + 0x15C);
        *damage = static_cast<int32_t>(static_cast<float>(*damage) * Config::Values::damage_mult);
    }
    if (Config::disable_recoil || isSniper || Config::banana_mode)
    {
        const float s = Config::banana_mode ? bananaRecoilScale : Config::Values::recoil_scale;
        putFloat(kRecoilX, -0.1f * s);
        putFloat(kRecoilY, 0.1f * s);
        putFloat(kRecoilZ, 0.05f * s);
        putFloat(kForce, 1000.f * s);
        putFloat(kShootBack, 1.f * s);
        putFloat(kBobSpeed, 0.45f * s);
    }
    if (Config::space_bullets)
        *reinterpret_cast<bool*>(bytes + kUseGravity) = false;
    if (Config::semi_auto)
    {
        *reinterpret_cast<bool*>(bytes + kAllowHolding) = false;
        *reinterpret_cast<bool*>(bytes + kSemiAuto) = true;
    }
    else if (Config::full_auto)
    {
        *reinterpret_cast<bool*>(bytes + kAllowHolding) = true;
        *reinterpret_cast<bool*>(bytes + kSemiAuto) = false;
    }

    return;
}

System_String_o* __stdcall hkSwearCheck(Chat_o* __this, System_String_o* str, MethodInfo* method)
{
    SyncSwearList(__this);

    if (ToggleFilterDisableCommand(str))
    {
        // Consume the local command so /fd is not sent to the server or shown
        // in chat. If allocation is unavailable, preserve the original string
        // rather than risking a null managed-string dereference.
        if (auto* empty = NewManagedString(""))
            return empty;
    }
    if (Config::swear_bypass)
        return str;

    return oSwearCheck(__this, str, method);
}

void __stdcall hkAddChat(Chat_o* __this, System_String_o* content, uint64_t steamId,
    uint16_t fromClient, const MethodInfo* method)
{
    // Some builds submit directly through AddChat without calling the
    // string-returning filter. Consume /fd here as a fallback.
    if (ToggleFilterDisableCommand(content))
        return;

    if (Globals::Hax::oAddChat)
        Globals::Hax::oAddChat(__this, content, steamId, fromClient, method);
}

void __stdcall hkBullet_Initialization(Bullet_o* __this, UnityEngine_Vector3_o dir, float bulletSpeed, int32_t damage, UnityEngine_LayerMask_o layerMask, bool local, bool useGravity, bool enableSmokeTrail, MethodInfo* method)
{
#ifdef DEBUG
    printf("[+] Bullet.Initialize() called!\n");
#endif

    if (Config::armor_piercing)
        __this->fields.penetrationAmount = 9999.f;
    else
        __this->fields.penetrationAmount = 15.f;

    const bool effectiveUseGravity = Config::space_bullets ? false : useGravity;
    const bool maceActive = Config::mace_mode && GetTickCount64() <= gMaceSmashUntilMs.load(std::memory_order_acquire);
    const float requestedSpeed = maceActive
        ? (std::max)(bulletSpeed, 220.f)
        : (Config::fast_bullets ? (bulletSpeed * Config::Values::bullet_speed_mult) : bulletSpeed);
    const bool validSpeed = std::isfinite(requestedSpeed);
    if (!validSpeed && Config::fast_bullets)
        DisableModule(Config::fast_bullets, ModuleId::FastBullets, "Fast Bullets", "CS", "bullet speed is non-finite");
    const float effectiveSpeed = validSpeed
        ? (std::max)(0.01f, (std::min)(requestedSpeed, 10000.f))
        : 1.f;
    const int32_t effectiveDamage = maceActive
        ? 9999
        : (Config::damage_boost ? static_cast<int32_t>(static_cast<float>(damage) * Config::Values::damage_mult) : damage);
    if (!std::isfinite(dir.fields.x) || !std::isfinite(dir.fields.y) || !std::isfinite(dir.fields.z))
    {
        if (Config::fast_bullets)
            DisableModule(Config::fast_bullets, ModuleId::FastBullets, "Fast Bullets", "CS", "bullet direction is non-finite");
        UnityEngine_Vector3_o safeDirection{};
        return oBullet_Initialization(__this, safeDirection, 1.f, damage, layerMask, local, useGravity, enableSmokeTrail, method);
    }

    return oBullet_Initialization(__this, dir, effectiveSpeed, effectiveDamage, layerMask, local, effectiveUseGravity, enableSmokeTrail, method);
}

void __stdcall hkClientPlayer_Update(Multiplayer_Client_ClientPlayer_o* __this, MethodInfo* method)
{
    if (oClientPlayer_Update)
        oClientPlayer_Update(__this, method);

    if (!__this)
        return;

    // Current ClientPlayer layout (Unity 2021.3.45f2 build):
    // isLocal 0x20, Id 0x38, IsLocal 0x3A, Dead 0x3B,
    // Kills 0x3C, Deaths 0x3E, nameText 0x68.
    const uintptr_t base = reinterpret_cast<uintptr_t>(__this);
    const bool isLocal = *reinterpret_cast<const bool*>(base + 0x3A);
    const bool isDead = *reinterpret_cast<const bool*>(base + 0x3B);
    const uint16_t id = *reinterpret_cast<const uint16_t*>(base + 0x38);
    const uint16_t kills = *reinterpret_cast<const uint16_t*>(base + 0x3C);
    const uint16_t deaths = *reinterpret_cast<const uint16_t*>(base + 0x3E);

    static ULONGLONG gLocalSpawnMs = 0;
    const ULONGLONG now = GetTickCount64();
    if (isLocal)
    {
        if (Globals::Hax::localPlayer != __this)
            gLocalSpawnMs = now;
        Globals::Hax::localPlayer = __this;
        ApplyCustomName();
    }

    if (Config::auto_respawn && isDead)
    {
        static ULONGLONG lastRespawnPress = 0;
        if (now - lastRespawnPress >= 75)
        {
            INPUT input{};
            input.type = INPUT_KEYBOARD;
            input.ki.wVk = VK_SPACE;
            SendInput(1, &input, sizeof(input));
            input.ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(1, &input, sizeof(input));
            lastRespawnPress = now;
        }
    }

    bool isNewPlayer = false;
    Globals::PlayerSnapshot snapshot{};
    snapshot.player = __this;
    snapshot.id = id;
    snapshot.steamId = 0;
    snapshot.health = 0;
    snapshot.maxHealth = 0;
    snapshot.kills = kills;
    snapshot.deaths = deaths;
    snapshot.isLocal = isLocal;
    snapshot.isDead = isDead;
    snapshot.lastSeenMs = now;
    ReadPlayerName(__this, snapshot.name, sizeof(snapshot.name));
    snapshot.hasPosition = ReadPlayerPosition(__this, snapshot.position);

    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        if (std::find(Globals::Hax::playerList.begin(), Globals::Hax::playerList.end(), __this) == Globals::Hax::playerList.end())
            Globals::Hax::playerList.push_back(__this);

        auto existing = std::find_if(Globals::Hax::playerSnapshots.begin(), Globals::Hax::playerSnapshots.end(),
            [__this](const Globals::PlayerSnapshot& item) { return item.player == __this; });
        if (existing == Globals::Hax::playerSnapshots.end())
        {
            Globals::Hax::playerSnapshots.push_back(snapshot);
            isNewPlayer = true;
        }
        else
        {
            *existing = snapshot;
        }
    }

    if (isNewPlayer && !snapshot.isLocal && Config::toast_player_events &&
        snapshot.name[0] && (now - gLocalSpawnMs) > 1500)
    {
        char msg[160]{};
        std::snprintf(msg, sizeof(msg), "%s joined (ID %u)", snapshot.name, static_cast<unsigned>(snapshot.id));
        Toasts::Push(Toasts::Type::Success, "Player Joined", msg);
    }

    if (isNewPlayer && !snapshot.isLocal && Config::admin_alerts &&
        LooksLikeAdminName(snapshot.name))
    {
        char msg[160]{};
        std::snprintf(msg, sizeof(msg), "%s (ID %u) may be staff",
            snapshot.name, static_cast<unsigned>(snapshot.id));
        Toasts::Push(Toasts::Type::Warning, "Admin Watch", msg, 5.0f);
    }
}

void __stdcall hkPlayerMovement_Update(PlayerMovement_o* __this, MethodInfo* method)
{
    if (!__this)
        return;

    if (Globals::Gui::menuOpen.load(std::memory_order_acquire))
    {
        if (oPlayerMovement_Update)
            oPlayerMovement_Update(__this, method);
        return;
    }

    // Current PlayerMovement layout: x 0x6C, y 0x70, jumpLeft 0x68,
    // maxJumpCount 0xD4. The old handler wrote fields removed by this build.
    static bool vWasDown = false;
    const bool chatInputOpen = PollChatInputState();
    const bool vDown = IsGameFocused() && !chatInputOpen && (GetAsyncKeyState('V') & 0x8000) != 0;
    if (__this && vDown && !vWasDown)
    {
        using tChangeNoClip = void(__fastcall*)(PlayerMovement_o*, const MethodInfo*);
        using tSetNoClip = void(__fastcall*)(PlayerMovement_o*, bool, const MethodInfo*);
        ResolveNoClipMethod();
        if (g_changeNoClip && g_changeNoClip->methodPointer)
        {
            if (g_changeNoClipArgs == 1)
            {
                g_noClipEnabled = !g_noClipEnabled;
                reinterpret_cast<tSetNoClip>(g_changeNoClip->methodPointer)(__this, g_noClipEnabled, g_changeNoClip);
            }
            else
            {
                reinterpret_cast<tChangeNoClip>(g_changeNoClip->methodPointer)(__this, g_changeNoClip);
                g_noClipEnabled = !g_noClipEnabled;
            }
            Toasts::Push(Toasts::Type::Info, "Noclip", g_noClipEnabled ? "Enabled" : "Disabled", 2.0f);
        }
        else
            Toasts::Push(Toasts::Type::Error, "Noclip", "Disabled: ChangeNoClip method was not found", 4.0f);
    }
    vWasDown = vDown;

    auto bytes = reinterpret_cast<unsigned char*>(__this);
    if (Config::cat_mode && Config::cat_auto_play)
    {
        static ULONGLONG nextCatMove = 0;
        const ULONGLONG now = GetTickCount64();
        if (now >= nextCatMove)
        {
            const int direction = static_cast<int>((now / 350) % 5);
            *reinterpret_cast<float*>(bytes + 0x6C) = direction == 0 ? -1.f : (direction == 1 ? 1.f : 0.f);
            *reinterpret_cast<float*>(bytes + 0x70) = direction == 2 ? 1.f : 0.f;
            nextCatMove = now + 350 + (now % 900);
        }
    }

    if (oPlayerMovement_Update)
        oPlayerMovement_Update(__this, method);

    // PlayerMovement's current generated layout exposes the speed fields
    // directly. Apply the configured speed after the game's own update so it
    // cannot be immediately overwritten by normal movement logic.
    static PlayerMovement_o* speedPlayer = nullptr;
    static float originalMoveSpeed = 0.f;
    static float originalMaxSpeed = 0.f;
    static float originalMaxAirSpeed = 0.f;
    if (speedPlayer != __this)
    {
        speedPlayer = __this;
        originalMoveSpeed = __this->fields.moveSpeed;
        originalMaxSpeed = __this->fields.maxSpeed;
        originalMaxAirSpeed = __this->fields.maxAirSpeed;
    }

    if (Config::super_speed)
    {
        const float configuredSpeed = Config::Values::movespeed;
        if (std::isfinite(configuredSpeed) && configuredSpeed > 0.f && configuredSpeed <= 10000.f)
        {
            __this->fields.moveSpeed = configuredSpeed;
            __this->fields.maxSpeed = (std::max)(originalMaxSpeed, configuredSpeed);
            __this->fields.maxAirSpeed = (std::max)(originalMaxAirSpeed, configuredSpeed);
        }
    }
    else
    {
        __this->fields.moveSpeed = originalMoveSpeed;
        __this->fields.maxSpeed = originalMaxSpeed;
        __this->fields.maxAirSpeed = originalMaxAirSpeed;
    }

    if (Config::frog_mode)
    {
        *reinterpret_cast<int32_t*>(bytes + 0xD4) = 99;
        *reinterpret_cast<int32_t*>(bytes + 0x68) = 99;
    }

    if (Config::fov_adjust)
    {
        if (InitRainbowInterop() && g_setFieldOfView && g_runtimeInvoke)
        {
            UnityEngine_Camera_o* camera = GetMainCameraSafe(g_getMainCamera);
            if (camera)
            {
                float fov = (std::max)(30.f, (std::min)(170.f, Config::Values::fov));
                void* args[] = { &fov };
                Il2CppException* exception = nullptr;
                g_runtimeInvoke(g_setFieldOfView, camera, args, &exception);
                if (exception)
                    DisableModule(Config::fov_adjust, ModuleId::FovAdjust, "FOV Adjust", "CS", "Camera.fieldOfView setter threw");
            }
        }
    }

    return;
}

void __stdcall hkClientPlayer_TakeDamage(Multiplayer_Client_ClientPlayer_o* __this, int32_t damage, UnityEngine_Vector3_o point, UnityEngine_Vector3_o normal, uint16_t fromClient, bool hitMarket, MethodInfo* method)
{
    printf("[+] ClientPlayer.TakeDamage() called!\n");
    if (Config::no_damage)
    {
        return;
        damage = 0;
        __this->fields.health = 9999;
        __this->fields.maxHealth = 9999;
    }
    
    return oClientPlayer_TakeDamage(__this, damage, point, normal, fromClient, hitMarket, method);
}

void __stdcall hkKickVote_Update(KickVote_o* __this, MethodInfo* method)
{
    if (oKickVote_Update)
        oKickVote_Update(__this, method);

    static int32_t lastAgreeCount = 0;
    static int32_t lastDisagreeCount = 0;
    if (__this && __this->klass && __this->klass->static_fields && __this->klass->static_fields->VoteKicking)
    {
        auto vote = __this->klass->static_fields->VoteKicking;
        const int32_t agreeCount = vote->fields.agreeCount;
        const int32_t disagreeCount = vote->fields.disAgreeCount;
        const bool voteActive = agreeCount > 0 || disagreeCount > 0;
        const bool voteStarted = voteActive && lastAgreeCount == 0 && lastDisagreeCount == 0;
        const bool countIncreased = agreeCount > lastAgreeCount || disagreeCount > lastDisagreeCount;
        if (Config::toast_network_events && (voteStarted || countIncreased))
        {
            char msg[128]{};
            std::snprintf(msg, sizeof(msg), "Kick vote active (%d yes / %d no)", agreeCount, disagreeCount);
            Toasts::Push(Toasts::Type::VoteKick, "Vote Kick", msg);
        }

        static bool antiVkHandled = false;
        const uint16_t localId = Globals::Hax::localPlayer
            ? *reinterpret_cast<const uint16_t*>(reinterpret_cast<uintptr_t>(Globals::Hax::localPlayer) + 0x38)
            : 0xFFFF;
        const uint16_t targetId = vote->fields.PlayerId;
        const bool targetsLocal = localId != 0xFFFF && targetId == localId;
        if (!voteActive)
            antiVkHandled = false;
        else if (Config::anti_vote_kick && targetsLocal && !antiVkHandled)
        {
            antiVkHandled = true;
            Toasts::Push(Toasts::Type::VoteKick, "Anti Vote Kick",
                Config::anti_vote_kick_action == 0 ? "Leaving server before the vote completes." : "Closing game before the vote completes.", 2.5f);
            if (Config::anti_vote_kick_action == 1)
                ExitProcess(0);
            else if (Globals::Hax::oNetworkManagerInstance && Globals::Hax::oDisconnectClient)
            {
                if (auto* manager = Globals::Hax::oNetworkManagerInstance(nullptr))
                    Globals::Hax::oDisconnectClient(manager, nullptr);
            }
        }
        lastAgreeCount = agreeCount;
        lastDisagreeCount = disagreeCount;

        if (Config::dictatorship)
        {
            vote->fields.agreeCount = 69;
            vote->fields.disAgreeCount = 0;
        }
    }
}

namespace
{
    struct NetSnapshot
    {
        bool valid{ false };
        bool connected{ false };
        bool gameStarted{ false };
        int32_t pingMs{ -1 };
        int32_t rawRttMs{ -1 };
        uint16_t clientTick{ 0 };
        uint16_t serverTick{ 0 };
        uint16_t tickTolerance{ 0 };
        int32_t bytesUp{ 0 };
        int32_t bytesDown{ 0 };
    };

    NetSnapshot ReadNetworkStateSafe()
    {
        NetSnapshot out{};
        __try
        {
            if (!Globals::Hax::oNetworkManagerInstance)
                return out;
            Multiplayer_NetworkManager_o* manager = Globals::Hax::oNetworkManagerInstance(nullptr);
            if (!manager)
                return out;

            // Current NetworkManager layout: Client +0x38, ByteUp +0x70,
            // ByteDown +0x78, ServerTick +0xA8, tolerance +0xB4.
            // Current Client layout: Connection +0x70.
            // Current Connection layout: RTT +0x12, SmoothRTT +0x14,
            // state +0x40.
            const uintptr_t managerBase = reinterpret_cast<uintptr_t>(manager);
            auto* client = *reinterpret_cast<unsigned char**>(managerBase + 0x38);
            out.valid = true;
            out.gameStarted = client != nullptr;
            out.clientTick = 0;
            out.serverTick = static_cast<uint16_t>(*reinterpret_cast<uint32_t*>(managerBase + 0xA8));
            out.tickTolerance = static_cast<uint16_t>(*reinterpret_cast<uint32_t*>(managerBase + 0xB4));
            out.bytesUp = *reinterpret_cast<int32_t*>(managerBase + 0x70);
            out.bytesDown = *reinterpret_cast<int32_t*>(managerBase + 0x78);

            auto* conn = client ? *reinterpret_cast<unsigned char**>(client + 0x70) : nullptr;
            if (conn)
            {
                const int32_t state = *reinterpret_cast<int32_t*>(conn + 0x40);
                out.connected = (state == 3);
                out.rawRttMs = static_cast<int32_t>(*reinterpret_cast<int16_t*>(conn + 0x12));
                const int32_t smooth = static_cast<int32_t>(*reinterpret_cast<int16_t*>(conn + 0x14));
                out.pingMs = smooth >= 0 ? smooth : out.rawRttMs;
            }
            return out;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            out.valid = false;
            return out;
        }
    }
}

void ApplyCustomName()
{
    if (!Config::name_changer || !Globals::Hax::localPlayer || !Config::custom_name[0])
        return;

    // The current build removed ClientPlayer.Username.  The visible player
    // label is now a TextMeshProUGUI at ClientPlayer + 0x68.  Update that
    // object through IL2CPP metadata instead of writing the stale field from
    // the old header.  This intentionally changes the local label only; the
    // server/Steam persona remains authoritative.
    __try
    {
        HMODULE gameAssembly = GetModuleHandleA("GameAssembly.dll");
        if (!gameAssembly)
            return;
        if (!g_stringNew)
            g_stringNew = reinterpret_cast<il2cpp_string_new_t>(GetProcAddress(gameAssembly, "il2cpp_string_new"));
        if (!g_stringNew)
            return;

        void* nameText = *reinterpret_cast<void**>(
            reinterpret_cast<uintptr_t>(Globals::Hax::localPlayer) + 0x68);
        if (!nameText)
            return;

        System_String_o* value = g_stringNew(Config::custom_name);
        if (!value)
            return;

        // Direct setter confirmed from the current dump:
        // TMPro.TextMeshProUGUI/TMP_Text.set_text, RVA 0x2EF5F0.
        using tSetText = void(__fastcall*)(void*, System_String_o*, MethodInfo*);
        auto setText = reinterpret_cast<tSetText>(Globals::Hax::gameAssembly + 0x2EF5F0);
        setText(nameText, value, nullptr);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        // The label may not exist during scene transitions.
    }
}

void PollNetworkAndPlayers()
{
    static ULONGLONG lastPollMs = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - lastPollMs < 100)
        return;
    lastPollMs = now;

    // Refresh transforms independently of ClientPlayer.Update. The radar and
    // ESP should follow live movement even when Unity does not invoke that
    // managed update on the same cadence as the render loop.
    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        for (auto& snapshot : Globals::Hax::playerSnapshots)
        {
            Vector3 position{};
            if (ReadPlayerPosition(snapshot.player, position))
            {
                snapshot.position = position;
                snapshot.hasPosition = true;
                snapshot.lastSeenMs = now;
            }
        }
    }

    static bool wasConnected = false;
    static bool wasStarted = false;
    static bool wasHighPing = false;
    static bool wasDesynced = false;
    static ULONGLONG lastPingToastMs = 0;
    static ULONGLONG lastDesyncToastMs = 0;
    static uint16_t lastServerTick = 0;
    static ULONGLONG lastServerTickChangeMs = 0;
    static ULONGLONG highDriftSinceMs = 0;

    const NetSnapshot net = ReadNetworkStateSafe();
    const bool connected = net.valid && net.connected;
    const int32_t drift = net.valid
        ? std::abs(static_cast<int32_t>(static_cast<int16_t>(net.clientTick - net.serverTick)))
        : 0;

    Globals::Net::isConnected.store(connected, std::memory_order_relaxed);
    Globals::Net::gameStarted.store(net.valid && net.gameStarted, std::memory_order_relaxed);
    Globals::Net::pingMs.store(connected ? net.pingMs : -1, std::memory_order_relaxed);
    Globals::Net::rawRttMs.store(connected ? net.rawRttMs : -1, std::memory_order_relaxed);
    Globals::Net::clientTick.store(net.clientTick, std::memory_order_relaxed);
    Globals::Net::serverTick.store(net.serverTick, std::memory_order_relaxed);
    Globals::Net::tickTolerance.store(net.tickTolerance, std::memory_order_relaxed);
    Globals::Net::tickDrift.store(drift, std::memory_order_relaxed);
    Globals::Net::bytesUp.store(net.bytesUp, std::memory_order_relaxed);
    Globals::Net::bytesDown.store(net.bytesDown, std::memory_order_relaxed);

    if (connected != wasConnected)
    {
        wasConnected = connected;
        wasHighPing = false;
        wasDesynced = false;
        highDriftSinceMs = 0;
        lastServerTick = net.serverTick;
        lastServerTickChangeMs = now;

        if (connected)
        {
            if (Config::toast_network_events)
                Toasts::Push(Toasts::Type::Success, "Connected", "Joined multiplayer session.");
        }
        else
        {
            if (Config::toast_network_events)
                Toasts::Push(Toasts::Type::Info, "Disconnected", "Left multiplayer session.");
            std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
            Globals::Hax::playerList.clear();
            Globals::Hax::playerSnapshots.clear();
            Globals::Hax::localPlayer = nullptr;
        }
    }

    const bool started = connected && net.gameStarted;
    if (!started && wasStarted)
    {
        // Match teardown destroys ClientPlayer/Camera objects before the
        // network singleton always reports disconnected. Drop all borrowed
        // pointers before the next ESP/radar frame can touch them.
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        Globals::Hax::playerList.clear();
        Globals::Hax::playerSnapshots.clear();
        Globals::Hax::localPlayer = nullptr;
        Globals::Hax::camera = nullptr;
    }
    if (started && !wasStarted && Config::toast_network_events)
        Toasts::Push(Toasts::Type::Accent, "Match Started", "Game is now live!");
    wasStarted = started;

    if (connected && net.pingMs >= 0)
    {
        if (net.pingMs >= Config::Values::ping_warn_ms)
        {
            if (!wasHighPing && Config::toast_network_events && (now - lastPingToastMs) > 10000)
            {
                lastPingToastMs = now;
                char msg[128]{};
                std::snprintf(msg, sizeof(msg), "Latency spiked to %d ms", net.pingMs);
                Toasts::Push(Toasts::Type::Warning, "High Ping", msg);
            }
            wasHighPing = true;
        }
        else if (wasHighPing && net.pingMs <= (std::max)(20, Config::Values::ping_warn_ms - 40))
        {
            wasHighPing = false;
            if (Config::toast_network_events && (now - lastPingToastMs) > 5000)
            {
                lastPingToastMs = now;
                char msg[128]{};
                std::snprintf(msg, sizeof(msg), "Latency recovered (%d ms)", net.pingMs);
                Toasts::Push(Toasts::Type::Success, "Ping Stabilized", msg);
            }
        }
    }

    bool desyncNow = false;
    bool stalled = false;
    if (connected && started)
    {
        if (net.serverTick != lastServerTick)
        {
            lastServerTick = net.serverTick;
            lastServerTickChangeMs = now;
        }
        else if (lastServerTickChangeMs != 0 && (now - lastServerTickChangeMs) > 2200)
        {
            stalled = true;
            desyncNow = true;
        }

        const int32_t driftLimit = (std::max)(static_cast<int32_t>(net.tickTolerance), 10);
        if (drift > driftLimit)
        {
            if (highDriftSinceMs == 0)
                highDriftSinceMs = now;
            else if ((now - highDriftSinceMs) > 600)
                desyncNow = true;
        }
        else
        {
            highDriftSinceMs = 0;
        }
    }
    Globals::Net::isDesynced.store(desyncNow, std::memory_order_relaxed);

    if (desyncNow)
    {
        if (!wasDesynced && Config::toast_network_events && (now - lastDesyncToastMs) > 8000)
        {
            lastDesyncToastMs = now;
            char msg[140]{};
            if (stalled)
                std::snprintf(msg, sizeof(msg), "Server tick stalled (Ping: %d ms)", net.pingMs);
            else
                std::snprintf(msg, sizeof(msg), "Tick drift %d ticks (tol %u)", drift, static_cast<unsigned>(net.tickTolerance));
            Toasts::Push(Toasts::Type::Error, "Server Desync", msg);
        }
        wasDesynced = true;
    }
    else if (wasDesynced)
    {
        wasDesynced = false;
        if (connected && Config::toast_network_events && (now - lastDesyncToastMs) > 4000)
        {
            lastDesyncToastMs = now;
            Toasts::Push(Toasts::Type::Success, "Sync Restored", "Client and server ticks aligned.");
        }
    }

    std::vector<std::string> leftNames;
    {
        std::lock_guard<std::mutex> lock(Globals::Hax::playerListMutex);
        auto it = Globals::Hax::playerSnapshots.begin();
        while (it != Globals::Hax::playerSnapshots.end())
        {
            if (it->lastSeenMs != 0 && (now - it->lastSeenMs) > 2200)
            {
                if (!it->isLocal && it->name[0])
                    leftNames.emplace_back(it->name);
                if (Globals::Hax::localPlayer == it->player)
                    Globals::Hax::localPlayer = nullptr;
                auto listIt = std::find(Globals::Hax::playerList.begin(), Globals::Hax::playerList.end(), it->player);
                if (listIt != Globals::Hax::playerList.end())
                    Globals::Hax::playerList.erase(listIt);
                it = Globals::Hax::playerSnapshots.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    if (connected && Config::toast_player_events)
    {
        for (const auto& name : leftNames)
        {
            char msg[160]{};
            std::snprintf(msg, sizeof(msg), "%s left the match", name.c_str());
            Toasts::Push(Toasts::Type::Warning, "Player Left", msg);
        }
    }
}

MH_STATUS InitHooks()
{
    std::vector<MH_STATUS> hooks_status{};

    Globals::Hax::oCreateExplosiveBullet = (tCreateExplosiveBullet)(Globals::Hax::gameAssembly + Offsets::Firearms::CreateExplosiveBullet);
    Globals::Hax::oAddChat = (tAddChat)(Globals::Hax::gameAssembly + Offsets::Chat::AddChat);
    Globals::Hax::oTransform = (tTransform)(Globals::Hax::gameAssembly + Offsets::Unity::transform);
    Globals::Hax::oPosition = (tPosition)(Globals::Hax::gameAssembly + Offsets::Unity::position);
    Globals::Hax::oCurrent = (tCurrent)(Globals::Hax::gameAssembly + Offsets::Unity::current);
    Globals::Hax::oWorldToScreenPoint = (tWorldToScreenPoint)(Globals::Hax::gameAssembly + Offsets::Unity::WorldToScreen);
    Globals::Hax::oOnEnable = (tOnEnable)(Globals::Hax::gameAssembly + Offsets::Outline::onEnable);
    Globals::Hax::oOnDisable = (tOnEnable)(Globals::Hax::gameAssembly + Offsets::Outline::onDisable);
    Globals::Hax::oNetworkManagerInstance = (tNetworkManagerInstance)(Globals::Hax::gameAssembly + Offsets::NetworkManager::Instance);
    Globals::Hax::oDisconnectClient = (tDisconnectClient)(Globals::Hax::gameAssembly + Offsets::NetworkManager::DisconnectClient);
    Globals::Hax::oSetMasterTextureLimit = (void(__fastcall*)(int32_t, MethodInfo*))(Globals::Hax::gameAssembly + Offsets::QualitySettings::SetMasterTextureLimit);
    Globals::Hax::oSetSoftParticles = (void(__fastcall*)(bool, MethodInfo*))(Globals::Hax::gameAssembly + Offsets::QualitySettings::SetSoftParticles);
    Globals::Hax::oSetVSyncCount = (void(__fastcall*)(int32_t, MethodInfo*))(Globals::Hax::gameAssembly + Offsets::QualitySettings::SetVSyncCount);
    Globals::Hax::oSetAntiAliasing = (void(__fastcall*)(int32_t, MethodInfo*))(Globals::Hax::gameAssembly + Offsets::QualitySettings::SetAntiAliasing);

    MH_STATUS status = MH_OK;

    // Chat swear filtering is optional at runtime.  If the current game build
    // does not expose the expected method, disable only this module and keep
    // the rest of the menu alive.
    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + Offsets::Chat::SwearCheck),
        reinterpret_cast<LPVOID>(&hkSwearCheck),
        reinterpret_cast<LPVOID*>(&oSwearCheck));
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + Offsets::Chat::SwearCheck));
        if (status != MH_OK)
            DisableModule(Config::swear_bypass, ModuleId::SwearBypass, "Swear Bypass", "SS", "hook enable failed");
    }
    else
    {
        DisableModule(Config::swear_bypass, ModuleId::SwearBypass, "Swear Bypass", "SS", "hook unavailable");
    }

    // AddChat is a fallback command boundary for builds where the text path
    // does not call SwearCheck before submitting the message. Keep this hook
    // optional so a changed chat signature cannot prevent other modules from
    // loading.
    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + Offsets::Chat::AddChat),
        reinterpret_cast<LPVOID>(&hkAddChat),
        reinterpret_cast<LPVOID*>(&Globals::Hax::oAddChat));
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + Offsets::Chat::AddChat));
        if (status != MH_OK)
            Globals::Hax::oAddChat = nullptr;
    }
    else
    {
        Globals::Hax::oAddChat = nullptr;
    }

    // Do not install the legacy gameplay hooks here.  These offsets were recovered
    // from an older GameAssembly build and are not valid for the current game.  The
    // old code claimed these hooks were disabled but still installed them, which is
    // why the DLL crashed when the multiplayer code ran during server join.
    // Gameplay hooks must be re-enabled only after their targets are resolved for
    // the current GameAssembly build.
    // ClientPlayer.Update was rechecked against the current dump (RVA 0x4E7290)
    // and its handler uses only the current raw field offsets.
    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x4E7290),
        reinterpret_cast<LPVOID>(&hkClientPlayer_Update),
        reinterpret_cast<LPVOID*>(&oClientPlayer_Update));
    hooks_status.push_back(status);
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x4E7290));
        hooks_status.push_back(status);
    }

    // Bullet.Initialization matches the current dump, including the trailing
    // enableSmokeTrail parameter.  penetrationAmount remains at +0xA0.
    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x2EFA50),
        reinterpret_cast<LPVOID>(&hkBullet_Initialization),
        reinterpret_cast<LPVOID*>(&oBullet_Initialization));
    hooks_status.push_back(status);
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x2EFA50));
        hooks_status.push_back(status);
    }

    // KickVote.Update and VoteKicking field offsets are unchanged in the
    // current dump. This powers the vote toast and optional anti-VK action.
    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x2E9A30),
        reinterpret_cast<LPVOID>(&hkKickVote_Update),
        reinterpret_cast<LPVOID*>(&oKickVote_Update));
    hooks_status.push_back(status);
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x2E9A30));
        hooks_status.push_back(status);
    }

    // Current PlayerMovement.Update RVA 0x504E10. The handler is limited to
    // verified fields and the public ChangeNoClip method.
    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x504E10),
        reinterpret_cast<LPVOID>(&hkPlayerMovement_Update),
        reinterpret_cast<LPVOID*>(&oPlayerMovement_Update));
    hooks_status.push_back(status);
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x504E10));
        hooks_status.push_back(status);
    }

    // Combat hooks: these RVAs and the raw field accesses in the handlers are
    // matched to the current Firearms dump.
    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x4233A0),
        reinterpret_cast<LPVOID>(&hkFirearms_Update),
        reinterpret_cast<LPVOID*>(&oFirearms_Update));
    hooks_status.push_back(status);
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x4233A0));
        hooks_status.push_back(status);
    }

    status = MH_CreateHook(
        reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x422440),
        reinterpret_cast<LPVOID>(&hkReload),
        reinterpret_cast<LPVOID*>(&oReload));
    hooks_status.push_back(status);
    if (status == MH_OK)
    {
        status = MH_EnableHook(reinterpret_cast<LPVOID>(Globals::Hax::gameAssembly + 0x422440));
        hooks_status.push_back(status);
    }
    
    for (auto status : hooks_status)
    {
        if (status != MH_OK)
            exit(1);
    }

    return MH_OK;
}
