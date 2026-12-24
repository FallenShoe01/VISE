#pragma once

#include <cstdint>

namespace vise::core {

// Keyboard input that VISE itself keeps from the runner, and the window-message half of
// everybody's key blocking in native mode.
//
// Menus hide keys by patching the runner's GetAsyncKeyState import. A native-mode runner
// (Darner Native) also counts the presses its window hears of, so a key hidden from the
// poll still reached the game as a one-frame press. RunnerKeyFilter looks at each key-down
// message before it is dispatched. If the runner's own import says the key is up while it is
// down, somebody hides it, and the message is marked as an auto-repeat, which the runner does
// not count. The message itself still goes to every window procedure.

// Set in the (64-bit) lParam of a key-down that was a first press before it was marked.
inline constexpr std::int64_t kHiddenPressMark = std::int64_t{1} << 62;
inline constexpr std::int64_t kKeyRepeatBit = std::int64_t{1} << 30;

// Whether a key-down is an auto-repeat, for VISE's own readers.
[[nodiscard]] constexpr bool key_message_repeats(std::int64_t lparam) noexcept
{
    return (lparam & kKeyRepeatBit) != 0 && (lparam & kHiddenPressMark) == 0;
}

[[nodiscard]] constexpr std::int64_t mark_hidden_press(std::int64_t lparam) noexcept
{
    return (lparam & kKeyRepeatBit) != 0 ? lparam : (lparam | kKeyRepeatBit | kHiddenPressMark);
}

// The keys every trainer menu navigates with.
[[nodiscard]] constexpr bool is_menu_navigation_key(std::uint32_t vk) noexcept
{
    switch (vk) {
    case 0x08: case 0x0D:                                  // Backspace, Enter
    case 0x21: case 0x22: case 0x23: case 0x24:            // Page Up/Down, End, Home
    case 0x25: case 0x26: case 0x27: case 0x28:            // arrows
    case 0x60: case 0x62: case 0x64: case 0x65: case 0x66: case 0x68: // numpad 0 2 4 5 6 8
        return true;
    default:
        return false;
    }
}

// `down`: Windows says the key is down. `runner_sees`: the runner's import says so.
// A tap that is over before its message is handled reads as up on both sides; then an open
// menu (`menu_open`) decides for its navigation keys.
[[nodiscard]] constexpr bool key_press_is_hidden(std::uint32_t vk, bool down, bool runner_sees,
                                                 bool menu_open) noexcept
{
    if (down)
        return !runner_sees;
    return menu_open && is_menu_navigation_key(vk);
}

inline constexpr std::uint64_t kScriptKeyBlockMs = 500;

// The whole keyboard is kept from the runner: until switched off (the console), or for
// kScriptKeyBlockMs after each call (a script that asks every frame).
void capture_runner_keys(bool on) noexcept;
void block_runner_keys_briefly() noexcept;

class RunnerKeyFilter {
public:
    RunnerKeyFilter() = default;
    ~RunnerKeyFilter() { stop(); }
    RunnerKeyFilter(const RunnerKeyFilter&) = delete;
    RunnerKeyFilter& operator=(const RunnerKeyFilter&) = delete;

    // Watches the game window's key messages if this is a native-mode process.
    // False: it is not, and nothing was started.
    bool start();
    // Puts back what start() and the two functions above changed.
    void stop() noexcept;
};

} // namespace vise::core
