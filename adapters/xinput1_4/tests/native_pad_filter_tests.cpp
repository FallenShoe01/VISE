#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include "../native_pad_filter.hpp"

#include <cstdio>

using namespace vise::xinput;

namespace {
int failures = 0;
int updates = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

struct Pad {
    std::uint8_t before[kPadButtonsOffset];
    std::uint32_t buttons;
    std::uint32_t after;
};

std::uint32_t held = 0xFFFCu;

// Stands in for the runner's function.
void runner_update(Pad* pad)
{
    ++updates;
    pad->buttons = held;
    pad->after = 0xFFFFFFFFu;
}
constexpr std::uint32_t RB = 1u << 3u, LB = 1u << 2u, A = 1u << 6u, Y = 1u << 4u, LEFT = 1u << 15u;
constexpr std::array<PadCombo, 2> menu{{{RB | LEFT, RB | LEFT}, {}}};

void test_combo_guard()
{
    const auto pad = [] { return false; };
    {
        PadComboGuard guard;
        check(guard.step(RB, menu, 150, 1000, pad) == 0u, "R1 waits");
        check(guard.step(RB | LEFT, menu, 150, 1080, pad) == 0u, "R1 + Left: the game gets neither");
        check(guard.step(RB | LEFT, menu, 150, 1900, pad) == 0u, "however long they are held");
        check(guard.step(RB, menu, 150, 1950, pad) == 0u, "nor the one let go last");
        check(guard.step(0u, menu, 150, 2000, pad) == 0u, "and no tap afterwards");
        check(guard.step(RB, menu, 150, 3000, pad) == 0u && guard.step(RB, menu, 150, 3151, pad) == RB,
              "R1 on its own is the game's after the window");
        check(guard.step(RB | LEFT, menu, 150, 3500, pad) == RB, "Left much later is no combo");
        check(guard.step(RB | LEFT, menu, 150, 3700, pad) == (RB | LEFT), "and goes to the game too");
    }
    {
        PadComboGuard guard;
        check(guard.step(LEFT, menu, 150, 1000, pad) == 0u && guard.step(RB | LEFT, menu, 150, 1050, pad) == 0u,
              "the other way round");
    }
    {
        PadComboGuard guard;
        check(guard.step(RB | LEFT, menu, 150, 1000, pad) == 0u && guard.step(RB | LEFT, menu, 150, 2000, pad) == 0u,
              "both at once");
    }
    {
        PadComboGuard guard;
        check(guard.step(RB, menu, 150, 1000, pad) == 0u, "a tap waits");
        check(guard.step(0u, menu, 150, 1080, pad) == RB, "and is played when let go");
        check(guard.step(0u, menu, 150, 1150, pad) == RB, "just as long");
        check(guard.step(0u, menu, 150, 1161, pad) == 0u, "and ends");
    }
    {
        PadComboGuard guard;
        check(guard.step(RB, menu, 150, 1000, pad) == 0u, "R1 waits");
        check(guard.step(RB | LB, menu, 150, 1030, pad) == (RB | LB), "L1 + R1 is the game's, at once");
        check(guard.step(A | Y, menu, 150, 1100, pad) == (A | Y), "other buttons are never delayed");
    }
    {
        PadComboGuard guard;
        check(guard.step(RB, menu, 150, 1000, [] { return true; }) == RB, "a key bound to R1 is not delayed");
    }
    {
        PadComboGuard guard;
        check(guard.step(RB, menu, 0, 1000, pad) == RB, "no window, no guard");
        check(guard.step(RB, menu, 150, 1010, pad) == RB, "a button held when the guard starts stays");
    }
    {
        constexpr std::array<PadCombo, 1> second_at_once{{{RB | A, RB}}};
        PadComboGuard guard;
        check(guard.step(A, second_at_once, 150, 1000, pad) == A, "A alone is not delayed");
        check(guard.step(0u, second_at_once, 150, 1100, pad) == 0u, "and leaves no tap");
        check(guard.step(RB, second_at_once, 150, 1200, pad) == 0u, "R1 is");
        check(guard.step(RB | A, second_at_once, 150, 1250, pad) == 0u, "R1 + A opens the menu only");
    }
}
} // namespace

int main()
{
    test_combo_guard();
    check(engine_buttons(0x1000u) == 1u << 6u, "A");
    check(engine_buttons(0x300Fu) == 0xF060u, "A, B and the d-pad");
    check(engine_buttons(0xFFFFu) == 0xFFFCu, "all fourteen buttons");
    check(native_pad_update() == nullptr, "not a native-mode process");

    auto* const code = static_cast<std::uint8_t*>(
        VirtualAlloc(nullptr, 0x1000u, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    // The "function" at +0x10 jumps to a far jump at +0x80, as the runner's own patch does.
    std::uint8_t* const entry = code + 0x10;
    std::uint8_t* const far_jump = code + 0x80;
    std::memset(entry, 0xCC, kPadUpdateEntry);
    entry[0] = 0xE9u;
    const std::int32_t relative = static_cast<std::int32_t>(far_jump - (entry + 5));
    std::memcpy(entry + 1, &relative, sizeof(relative));
    far_jump[0] = 0x48u;
    far_jump[1] = 0xB8u;
    const auto target = reinterpret_cast<std::uintptr_t>(&runner_update);
    std::memcpy(far_jump + 2, &target, sizeof(target));
    far_jump[10] = 0xFFu;
    far_jump[11] = 0xE0u;

    using Update = void (*)(Pad*);
    const auto update = reinterpret_cast<Update>(reinterpret_cast<void*>(entry));

    entry[9] = 0x90u; // not how a runner leaves it
    check(install_pad_filter(entry, &after_pad_update) == nullptr, "other code is left alone");
    entry[9] = 0xCCu;

    PadStub* const stub = install_pad_filter(entry, &after_pad_update);
    check(stub != nullptr, "installs");
    if (stub == nullptr)
        return 1;
    Pad pad{};
    update(&pad);
    check(updates == 1 && pad.buttons == 0xFFFCu, "no menu: every button passes");
    filter_native_pad(0x300Fu);
    update(&pad);
    check(updates == 2 && pad.buttons == (0xFFFCu & ~0xF060u), "a menu's buttons are taken out");
    check(pad.after == 0xFFFFFFFFu && pad.before[kPadButtonsOffset - 1u] == 0u, "nothing beside them is touched");
    filter_native_pad(0u);
    update(&pad);
    check(pad.buttons == 0xFFFCu, "and come back");

    held = 0u;
    update(&pad);
    const std::uint32_t combo = 0x0204u; // RB + d-pad left
    guard_native_pad_combos(1u, &combo, 1u, 150u);
    held = RB;
    update(&pad);
    check(pad.buttons == 0u, "R1 is held back from the game");
    held = RB | LEFT;
    update(&pad);
    check(pad.buttons == 0u, "and so is the combo");
    held = 0u;
    update(&pad);
    guard_native_pad_combos(1u, nullptr, 0u, 0u);
    held = RB;
    update(&pad);
    check(pad.buttons == RB, "no combos: R1 plays at once");
    DWORD64 image = 0;
    check(RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(stub->code) + 20u, &image, nullptr) != nullptr,
          "the stub can be unwound");
    return failures == 0 ? 0 : 1;
}
