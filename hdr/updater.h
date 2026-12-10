#pragma once

#include <Windows.h>

namespace Updater
{
    inline constexpr const char* kCurrentVersion = "v1.6.0";
    void Start(HMODULE module);
}
