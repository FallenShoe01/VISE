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

// Stands in for the runner's function: every button is down.
void runner_update(Pad* pad)
{
    ++updates;
    pad->buttons = 0xFFFCu;
    pad->after = 0xFFFFFFFFu;
}
} // namespace

int main()
{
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
    check(install_pad_filter(entry) == nullptr, "other code is left alone");
    entry[9] = 0xCCu;

    PadStub* const stub = install_pad_filter(entry);
    check(stub != nullptr, "installs");
    if (stub == nullptr)
        return 1;
    Pad pad{};
    update(&pad);
    check(updates == 1 && pad.buttons == 0xFFFCu, "no menu: every button passes");
    InterlockedExchange(&stub->mask, static_cast<LONG>(engine_buttons(0x300Fu)));
    update(&pad);
    check(updates == 2 && pad.buttons == (0xFFFCu & ~0xF060u), "a menu's buttons are taken out");
    check(pad.after == 0xFFFFFFFFu && pad.before[kPadButtonsOffset - 1u] == 0u, "nothing beside them is touched");
    InterlockedExchange(&stub->mask, 0);
    update(&pad);
    check(pad.buttons == 0xFFFCu, "and come back");
    DWORD64 image = 0;
    check(RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(stub->code) + 20u, &image, nullptr) != nullptr,
          "the stub can be unwound");
    return failures == 0 ? 0 : 1;
}
