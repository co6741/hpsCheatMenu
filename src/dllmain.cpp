// dllmain.cpp : Defines the entry point for the DLL application.
#include <Windows.h>
#include <cstdio>
#include <cstdlib>
#include <conio.h>
#include <iostream>
#include <thread>
#include <MinHook.h>
#include <d3d11.h>
#include <string>

#include "../hdr/utils.h"
#include "../hdr/offsets.h"
#include "../hdr/hax.h"
#include "../hdr/config.h"
#include "../hdr/globals.h"
#include "../hdr/updater.h"

void HackThread(LPVOID hModule)
{
    Globals::Hax::gameAssembly = (uintptr_t)GetModuleHandle("GameAssembly.dll");

    FILE* fp = NULL;
    MH_STATUS hax_status = MH_ERROR_NOT_INITIALIZED;
    bool kiero_status = false;

    fp = CreateConsole();

    printf("[+] DLL injected!\n");

    do
    {
        try
        {

            if (kiero::init(kiero::RenderType::D3D11) == kiero::Status::Success)
            {
                printf("[+] Kiero init success\n");
                kiero::bind(8, (void**)&Globals::Gui::oPresent, hkPresent);
                kiero_status = true;
            }

        }
        catch (...) {
            printf("FAILED\n");
        }


    } while (!kiero_status);

    printf("[+] Kiero hooks created successfully!\n");
    InitHooks();
    Updater::Start(static_cast<HMODULE>(hModule));
    printf("[+] Cheat hooks created successfully!\n");

    FreeConsole();
    fclose(fp);
    // Do not unload from a live game callback.  The old END-key path could
    // tear down hooks while Present/WndProc was still executing and crash.
    while (!Globals::Gui::requestUnload.load(std::memory_order_acquire))
        Sleep(200);

    while (Globals::Gui::presentActive.load(std::memory_order_acquire))
        Sleep(10);

    if (Globals::Gui::window && Globals::Gui::oWndProc)
        SetWindowLongPtr(Globals::Gui::window, GWLP_WNDPROC, (LONG_PTR)Globals::Gui::oWndProc);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    kiero::shutdown();
    MH_DisableHook(MH_ALL_HOOKS);
    ShutdownCatChatWorker();
    FreeLibraryAndExitThread(static_cast<HMODULE>(hModule), EXIT_SUCCESS);
}

BOOL APIENTRY DllMain(HMODULE hModule,
    DWORD  ul_reason_for_call,
    LPVOID lpReserved
)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);
        const HANDLE hThread = CreateThread(NULL, NULL, (LPTHREAD_START_ROUTINE)HackThread, hModule, NULL, NULL);
        
        if (hThread)
            CloseHandle(hThread); // so?
    }

    return TRUE;
}

