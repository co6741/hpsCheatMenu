#pragma once

namespace Toasts
{
    enum class Type
    {
        Info,
        Success,
        Warning,
        Error,
        Accent,
        VoteKick
    };

    void Push(Type type, const char* title, const char* message, float durationSec = -1.f);
    void Clear();
    void Render();
}
