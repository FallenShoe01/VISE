#pragma once

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>

namespace vise::core {

// The library a native-mode runner keeps its own code in, or null. There the process's
// program is the game itself, and keys are polled by this library (Darner Native, Hustler).
// The program imports it, so it is loaded before VISE starts.
inline HMODULE native_mode_library() noexcept
{
    const HMODULE darner = GetModuleHandleW(L"darner_native.dll");
    return darner != nullptr ? darner : GetModuleHandleW(L"hustler_game.dll");
}

// The module whose key-state imports feed the game: the runner's executable, or a
// native-mode runner's library.
inline HMODULE key_poll_module() noexcept
{
    const HMODULE library = native_mode_library();
    return library != nullptr ? library : GetModuleHandleW(nullptr);
}

} // namespace vise::core

#endif
