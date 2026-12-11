#pragma once

#include <Windows.h>

namespace Updater
{
    inline constexpr const char* kCurrentVersion = "v1.6.1";
    void Start(HMODULE module);
}
