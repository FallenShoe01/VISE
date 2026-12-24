#pragma once

// Darner Native reads PlayStation, SDL and other pads itself, past XInput, so this proxy's
// suppress mask hid a menu's buttons for Xbox pads only. All pads (and the keys bound to pad
// buttons) come together in the runner's replacement of the engine's "pad object reads its
// pad" function. Its jump is led through a small stub that calls after_pad_update() below,
// which takes a menu's buttons out of the pad object.

#include "pad_combo_guard.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace vise::xinput {

// Build 1.0.2.1.
inline constexpr std::uint32_t kPadUpdateRva = 0x07A4150u;
inline constexpr std::uint32_t kPadUpdateTimestamp = 0x6AF783D4u;
inline constexpr std::size_t kPadUpdateEntry = 19u; // whole instructions the runner replaced
inline constexpr std::uint8_t kPadButtonsOffset = 0x30u;

// XInput's button bits as the engine's (1 << its number for the button).
[[nodiscard]] constexpr std::uint32_t engine_buttons(std::uint16_t xinput) noexcept
{
    constexpr struct { std::uint16_t from; std::uint8_t number; } map[] = {
        {0x0100u, 2u}, {0x0200u, 3u}, {0x8000u, 4u}, {0x2000u, 5u}, {0x1000u, 6u},
        {0x4000u, 7u}, {0x0020u, 8u}, {0x0040u, 9u}, {0x0080u, 10u}, {0x0010u, 11u},
        {0x0001u, 12u}, {0x0008u, 13u}, {0x0002u, 14u}, {0x0004u, 15u},
    };
    std::uint32_t out = 0u;
    for (const auto& button : map) {
        if ((xinput & button.from) != 0u)
            out |= 1u << button.number;
    }
    return out;
}

// The entry as a runner that replaced the function leaves it: E9 rel32, then int3.
[[nodiscard]] inline bool is_replaced_entry(const std::uint8_t* entry) noexcept
{
    if (entry[0] != 0xE9u)
        return false;
    for (std::size_t i = 5u; i < kPadUpdateEntry; ++i) {
        if (entry[i] != 0xCCu)
            return false;
    }
    return true;
}

// The page is never freed: the runner may be in it at any time.
struct PadStub {
    std::uint8_t code[64];
    std::uint8_t unwind[8];
    RUNTIME_FUNCTION function;
};

[[nodiscard]] inline PadStub* allocate_near(std::uintptr_t target) noexcept
{
    constexpr std::uintptr_t step = 0x10000u;
    constexpr std::uintptr_t reach = 0x7FF00000u;
    for (std::uintptr_t distance = step; distance < reach; distance += step) {
        for (const bool above : {false, true}) {
            if (!above && target < distance + step)
                continue;
            const std::uintptr_t at = (above ? target + distance : target - distance) & ~(step - 1u);
            MEMORY_BASIC_INFORMATION info{};
            if (VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof(info)) == 0u || info.State != MEM_FREE)
                continue;
            if (void* page = VirtualAlloc(reinterpret_cast<void*>(at), 0x1000u, MEM_RESERVE | MEM_COMMIT,
                                          PAGE_EXECUTE_READWRITE))
                return static_cast<PadStub*>(page);
        }
    }
    return nullptr;
}

// Leads the jump at `entry` through a new stub. Null, and nothing changed, if it is not a
// replaced entry. The first eight bytes are exchanged at once: the game may be running them.
[[nodiscard]] inline PadStub* install_pad_filter(std::uint8_t* entry,
                                                 void(__cdecl* handler)(std::uint8_t*) noexcept) noexcept
{
    if ((reinterpret_cast<std::uintptr_t>(entry) & 7u) != 0u || !is_replaced_entry(entry))
        return nullptr;
    LONG64 before = 0;
    std::memcpy(&before, entry, sizeof(before));
    std::int32_t relative = 0;
    std::memcpy(&relative, entry + 1, sizeof(relative));
    const auto next = reinterpret_cast<std::uintptr_t>(entry) + 5u + static_cast<std::intptr_t>(relative);

    PadStub* const stub = allocate_near(reinterpret_cast<std::uintptr_t>(entry));
    if (stub == nullptr)
        return nullptr;
    std::uint8_t* out = stub->code;
    const auto put = [&out](std::initializer_list<std::uint8_t> bytes) {
        for (const std::uint8_t byte : bytes)
            *out++ = byte;
    };
    const auto address = [&out](std::uintptr_t value) {
        std::memcpy(out, &value, sizeof(value));
        out += sizeof(value);
    };
    put({0x53});                                      // push rbx
    put({0x48, 0x83, 0xEC, 0x20});                    // sub rsp, 20h
    put({0x48, 0x89, 0xCB});                          // mov rbx, rcx
    put({0x48, 0xB8}); address(next);                 // mov rax, next
    put({0xFF, 0xD0});                                // call rax
    put({0x48, 0x89, 0xD9});                          // mov rcx, rbx
    put({0x48, 0xB8}); address(reinterpret_cast<std::uintptr_t>(handler)); // mov rax, handler
    put({0xFF, 0xD0});                                // call rax
    put({0x48, 0x83, 0xC4, 0x20});                    // add rsp, 20h
    put({0x5B, 0xC3});                                // pop rbx; ret
    const std::uint8_t unwind[8] = {0x01, 0x05, 0x02, 0x00, 0x05, 0x32, 0x01, 0x30};
    std::memcpy(stub->unwind, unwind, sizeof(unwind));
    stub->function.BeginAddress = static_cast<DWORD>(offsetof(PadStub, code));
    stub->function.EndAddress = static_cast<DWORD>(out - stub->code);
    stub->function.UnwindData = static_cast<DWORD>(offsetof(PadStub, unwind));
    (void)RtlAddFunctionTable(&stub->function, 1u, reinterpret_cast<DWORD64>(stub));
    (void)FlushInstructionCache(GetCurrentProcess(), stub->code, sizeof(stub->code));

    const auto distance = reinterpret_cast<std::intptr_t>(stub->code) - reinterpret_cast<std::intptr_t>(entry + 5);
    const auto jump = static_cast<std::int32_t>(distance);
    std::uint8_t bytes[8];
    std::memcpy(bytes, entry, sizeof(bytes));
    std::memcpy(bytes + 1, &jump, sizeof(jump));
    LONG64 after = 0;
    std::memcpy(&after, bytes, sizeof(after));
    DWORD old = 0;
    if (jump == distance && VirtualProtect(entry, 8u, PAGE_EXECUTE_READWRITE, &old)) {
        const bool ours = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(entry), after, before) == before;
        DWORD ignored = 0;
        (void)VirtualProtect(entry, 8u, old, &ignored);
        (void)FlushInstructionCache(GetCurrentProcess(), entry, 8u);
        if (ours)
            return stub;
    }
    (void)RtlDeleteFunctionTable(&stub->function);
    (void)VirtualFree(stub, 0u, MEM_RELEASE);
    return nullptr;
}

// The pad function of the program, if this is a native-mode process of the known build.
[[nodiscard]] inline std::uint8_t* native_pad_update() noexcept
{
    if (GetModuleHandleW(L"darner_native.dll") == nullptr && GetModuleHandleW(L"hustler_game.dll") == nullptr)
        return nullptr;
    auto* const base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
        base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != kPadUpdateTimestamp ||
        nt->OptionalHeader.SizeOfImage < kPadUpdateRva + 0x1000u)
        return nullptr;
    return base + kPadUpdateRva;
}

inline constexpr std::size_t kComboOwners = 2u;    // VISE Menu, and the menus VISE knows of
inline constexpr std::size_t kCombosPerOwner = 16u;

struct NativePadState {
    std::atomic<std::uint32_t> mask{0u}; // engine buttons an open menu keeps
    std::array<std::array<std::atomic<std::uint64_t>, kCombosPerOwner>, kComboOwners> combos{};
    std::array<std::atomic<std::uint32_t>, kComboOwners> window_ms{};
};

inline NativePadState& native_pad_state() noexcept
{
    static NativePadState state;
    return state;
}

// Whether a key or mouse button is down: then the runner may have made the pad button of it.
[[nodiscard]] inline bool keyboard_in_use() noexcept
{
    for (int key = 1; key < 0xFF; ++key) {
        if (key >= 0xC3 && key <= 0xDA) // Windows' own names for pad buttons
            continue;
        if ((GetAsyncKeyState(key) & 0x8000) != 0)
            return true;
    }
    return false;
}

// After a pad object read its pad, on the engine's one thread for that.
inline void __cdecl after_pad_update(std::uint8_t* pad) noexcept
{
    struct Seen {
        const std::uint8_t* pad = nullptr;
        PadComboGuard guard;
    };
    static std::array<Seen, 4> seen; // the engine has four
    NativePadState& state = native_pad_state();
    std::uint32_t buttons = 0u;
    std::memcpy(&buttons, pad + kPadButtonsOffset, sizeof(buttons));

    std::array<PadCombo, kComboOwners * kCombosPerOwner> combos{};
    std::size_t count = 0u;
    std::uint32_t window = 0u;
    for (std::size_t owner = 0u; owner < kComboOwners; ++owner) {
        for (const auto& packed : state.combos[owner]) {
            const std::uint64_t value = packed.load(std::memory_order_relaxed);
            if (value != 0u)
                combos[count++] = {static_cast<std::uint32_t>(value), static_cast<std::uint32_t>(value >> 32u)};
        }
        window = (std::max)(window, state.window_ms[owner].load(std::memory_order_relaxed));
    }
    for (Seen& entry : seen) {
        if (entry.pad != nullptr && entry.pad != pad)
            continue;
        entry.pad = pad;
        buttons = entry.guard.step(buttons, combos, window, static_cast<std::int64_t>(GetTickCount64()),
                                   [] { return keyboard_in_use(); });
        break;
    }
    buttons &= ~state.mask.load(std::memory_order_acquire);
    std::memcpy(pad + kPadButtonsOffset, &buttons, sizeof(buttons));
}

// Puts the filter in, once the runner has replaced the engine's function.
inline void ensure_native_pad_filter() noexcept
{
    static std::atomic<bool> settled{false};
    static std::atomic_flag busy = ATOMIC_FLAG_INIT;
    if (settled.load(std::memory_order_acquire) || busy.test_and_set(std::memory_order_acq_rel))
        return;
    if (std::uint8_t* const entry = native_pad_update(); entry != nullptr && is_replaced_entry(entry)) {
        // The stub calls into this DLL from now on.
        HMODULE pinned = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                               reinterpret_cast<LPCWSTR>(&after_pad_update), &pinned) != FALSE)
            (void)install_pad_filter(entry, &after_pad_update);
        settled.store(true, std::memory_order_release);
    }
    busy.clear(std::memory_order_release);
}

// The buttons an open menu keeps from the game.
inline void filter_native_pad(std::uint16_t xinput_mask) noexcept
{
    native_pad_state().mask.store(engine_buttons(xinput_mask), std::memory_order_release);
    if (xinput_mask != 0u)
        ensure_native_pad_filter();
}

// The combos `owner`'s menus open on: XInput buttons, two in the low half of each, and in the
// high half those that need no holding back when they come first. May be called again and again.
inline void guard_native_pad_combos(std::uint32_t owner, const std::uint32_t* combos, std::uint32_t count,
                                    std::uint32_t window_ms) noexcept
{
    if (owner >= kComboOwners || (combos == nullptr && count != 0u))
        return;
    NativePadState& state = native_pad_state();
    for (std::size_t i = 0u; i < kCombosPerOwner; ++i) {
        std::uint64_t packed = 0u;
        if (i < count) {
            const std::uint32_t buttons = engine_buttons(static_cast<std::uint16_t>(combos[i]));
            const std::uint32_t at_once = engine_buttons(static_cast<std::uint16_t>(combos[i] >> 16u));
            packed = buttons | (static_cast<std::uint64_t>(buttons & ~at_once) << 32u);
        }
        state.combos[owner][i].store(packed, std::memory_order_relaxed);
    }
    state.window_ms[owner].store(count != 0u ? (std::min)(window_ms, 400u) : 0u, std::memory_order_relaxed);
    if (count != 0u)
        ensure_native_pad_filter();
}

} // namespace vise::xinput
