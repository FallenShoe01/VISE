// A native-mode runner (Darner Native) polls keys from its own library, darner_native.dll:
// the process's program is the game. The keyboard block has to reach that library's imports.
#include "vicehook_keys.hpp"

#include <vise/key_poll_module.hpp>

#include <atomic>
#include <cstdio>

namespace {
constexpr int polled_key = 0x41;
std::atomic<int> asked{0};

bool hide(int vk) noexcept
{
    if (vk == polled_key)
        ++asked;
    return true;
}

bool blank() noexcept
{
    return false;
}

int failures = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}
} // namespace

int main()
{
    check(vise::core::native_mode_library() == nullptr, "no native library yet");
    check(vise::core::key_poll_module() == GetModuleHandleW(nullptr), "falls back to the program");

    const HMODULE library = LoadLibraryW(L"darner_native.dll");
    check(library != nullptr, "darner_native.dll loads");
    if (library == nullptr)
        return 1;
    check(vise::core::key_poll_module() == library, "the library polls the keys");

    using PollFn = SHORT(WINAPI*)(int);
    const auto poll = reinterpret_cast<PollFn>(
        reinterpret_cast<void*>(GetProcAddress(library, "poll_async")));
    check(poll != nullptr, "poll_async");
    if (poll == nullptr)
        return 1;

    (void)poll(polled_key);
    check(asked == 0, "not blocked before install");
    check(vise::compat::install_game_keyboard_block(&hide, &blank), "the block found the import");
    check(poll(polled_key) == 0, "a hidden key reads as up");
    check(asked == 1, "the library's poll goes through the block");
    vise::compat::uninstall_game_keyboard_block();
    (void)poll(polled_key);
    check(asked == 1, "the import is put back");
    return failures == 0 ? 0 : 1;
}
