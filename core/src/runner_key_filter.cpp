#include <vise/runner_key_filter.hpp>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>

#include <vise/key_poll_module.hpp>
#include <vise/pad_combos.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>

namespace vise::core {
namespace {

using AsyncKeyFn = SHORT(WINAPI*)(int);

constexpr std::size_t kMaxSlots = 4;

struct KeySlots {
    std::array<void**, kMaxSlots> at{};
    std::size_t count = 0;
};

// Where `module` keeps its imports of GetAsyncKeyState.
KeySlots find_key_slots(HMODULE module) noexcept
{
    KeySlots found{};
    if (module == nullptr)
        return found;
    auto* base = reinterpret_cast<std::uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return found;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return found;
    const DWORD size = nt->OptionalHeader.SizeOfImage;
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (imports == 0u || imports >= size)
        return found;
    const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports);
    for (; desc->Name != 0u; ++desc) {
        if (desc->OriginalFirstThunk == 0u || desc->OriginalFirstThunk >= size ||
            desc->FirstThunk == 0u || desc->FirstThunk >= size)
            continue;
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + desc->OriginalFirstThunk);
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        for (; names->u1.AddressOfData != 0u; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) || names->u1.AddressOfData >= size)
                continue;
            const auto* name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(name->Name), "GetAsyncKeyState") == 0 &&
                found.count < kMaxSlots)
                found.at[found.count++] = reinterpret_cast<void**>(&slots->u1.Function);
        }
    }
    return found;
}

// user32's own function. Mods patch the imports of modules beside the game, this one's too.
AsyncKeyFn windows_key_state() noexcept
{
    static const auto function = reinterpret_cast<AsyncKeyFn>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetAsyncKeyState")));
    return function;
}

// ---- The whole keyboard kept from the runner --------------------------------

std::atomic<bool> g_captured{false};
std::atomic<std::uint64_t> g_blocked_until{0};
std::atomic<AsyncKeyFn> g_next{nullptr};
std::mutex g_patch_mutex;
KeySlots g_patched{};

SHORT WINAPI runner_key_state(int vk)
{
    if (vk >= 0x08 && vk <= 0xFE &&
        (g_captured.load(std::memory_order_acquire) ||
         GetTickCount64() < g_blocked_until.load(std::memory_order_acquire)))
        return 0;
    const auto next = g_next.load(std::memory_order_acquire);
    return next != nullptr ? next(vk) : static_cast<SHORT>(0);
}

bool write_slot(void** slot, void* value) noexcept
{
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old))
        return false;
    InterlockedExchangePointer(slot, value);
    DWORD ignored = 0;
    (void)VirtualProtect(slot, sizeof(void*), old, &ignored);
    return true;
}

// Only once something is to be blocked: a runner nobody blocks keeps its imports.
void patch_runner() noexcept
{
    std::scoped_lock lock(g_patch_mutex);
    if (g_patched.count != 0u)
        return;
    auto* const ours = reinterpret_cast<void*>(&runner_key_state);
    const KeySlots slots = find_key_slots(key_poll_module());
    for (std::size_t i = 0; i < slots.count; ++i) {
        void* const current = *slots.at[i];
        if (current == nullptr || current == ours)
            continue;
        if (g_next.load(std::memory_order_relaxed) == nullptr)
            g_next.store(reinterpret_cast<AsyncKeyFn>(current), std::memory_order_release);
        if (write_slot(slots.at[i], ours))
            g_patched.at[g_patched.count++] = slots.at[i];
    }
}

void unpatch_runner() noexcept
{
    std::scoped_lock lock(g_patch_mutex);
    g_captured.store(false, std::memory_order_release);
    g_blocked_until.store(0u, std::memory_order_release);
    if (g_patched.count == 0u)
        return;
    auto* const ours = reinterpret_cast<void*>(&runner_key_state);
    auto* const next = reinterpret_cast<void*>(g_next.load(std::memory_order_acquire));
    bool all = true;
    for (std::size_t i = 0; i < g_patched.count; ++i) {
        if (*g_patched.at[i] != ours || !write_slot(g_patched.at[i], next))
            all = false;
    }
    if (!all) {
        // Another mod's patch still calls ours.
        HMODULE pinned = nullptr;
        (void)GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                 reinterpret_cast<LPCWSTR>(&runner_key_state), &pinned);
        return; // g_patched stays: nothing is to be patched twice.
    }
    g_patched = {};
    g_next.store(nullptr, std::memory_order_release);
}

// ---- The window's messages, in native mode ----------------------------------

KeySlots g_native_slots{};

bool menu_open() noexcept
{
    using MaskFn = std::uint32_t(__cdecl*)();
    // Null until the proxy is there. It stays loaded while the game runs.
    static std::atomic<MaskFn> mask{nullptr};
    MaskFn ask = mask.load(std::memory_order_acquire);
    if (ask == nullptr) {
        const HMODULE proxy = GetModuleHandleW(L"xinput1_4.dll");
        if (proxy != nullptr)
            ask = reinterpret_cast<MaskFn>(reinterpret_cast<void*>(
                GetProcAddress(proxy, "vise_xinput_get_all_suppress_masks")));
        mask.store(ask, std::memory_order_release);
    }
    return ask != nullptr && ask() != 0u;
}

bool hidden_from_runner(int vk) noexcept
{
    const auto windows = windows_key_state();
    if (windows == nullptr || g_native_slots.count == 0u)
        return false;
    bool down = windows(vk) < 0;
    bool seen = true;
    if (down) {
        for (std::size_t i = 0; i < g_native_slots.count; ++i) {
            const auto poll = reinterpret_cast<AsyncKeyFn>(*g_native_slots.at[i]);
            if (poll != nullptr && poll(vk) >= 0)
                seen = false;
        }
        // Let go between the two questions: that is nobody's hiding.
        if (!seen)
            down = windows(vk) < 0;
    }
    return key_press_is_hidden(static_cast<std::uint32_t>(vk), down, seen, menu_open());
}

LRESULT CALLBACK before_dispatch(int code, WPARAM wparam, LPARAM lparam)
{
    if (code == HC_ACTION && lparam != 0) {
        auto* const message = reinterpret_cast<MSG*>(lparam);
        if ((message->message == WM_KEYDOWN || message->message == WM_SYSKEYDOWN) &&
            (message->lParam & kKeyRepeatBit) == 0 && hidden_from_runner(static_cast<int>(message->wParam & 0xFF)))
            message->lParam = static_cast<LPARAM>(mark_hidden_press(message->lParam));
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

struct Biggest {
    DWORD process = GetCurrentProcessId();
    DWORD thread = 0;
    std::int64_t area = 0;
};

BOOL CALLBACK look_at_window(HWND window, LPARAM lparam)
{
    auto* const best = reinterpret_cast<Biggest*>(lparam);
    DWORD process = 0;
    const DWORD thread = GetWindowThreadProcessId(window, &process);
    RECT area{};
    if (process != best->process || !IsWindowVisible(window) || !GetClientRect(window, &area))
        return TRUE;
    const std::int64_t size = static_cast<std::int64_t>(area.right) * area.bottom;
    if (size > best->area) {
        best->area = size;
        best->thread = thread;
    }
    return TRUE;
}

DWORD game_window_thread() noexcept
{
    Biggest best{};
    (void)EnumWindows(&look_at_window, reinterpret_cast<LPARAM>(&best));
    return best.thread;
}

std::mutex g_watch_mutex;
std::thread g_watcher;
HANDLE g_stop = nullptr;

// Tells the pad proxy which button combos Kerosene and ViceMenu open on, so that the first
// button of one does not play. Kerosene's own guard needs the game's GameInput, which native mode does not have.
class MenuCombos {
public:
    void update() noexcept
    {
        try {
            refresh();
            tell();
        } catch (...) {
            // Unreadable settings: the last ones stay.
        }
    }
    void clear() noexcept
    {
        settings_ = {};
        send(settings_);
    }

private:
    void refresh()
    {
        const HMODULE menu = GetModuleHandleW(L"Kerosene.asi");
        if (menu == nullptr) {
            settings_ = {};
            read_ = false;
            return;
        }
        std::wstring name(32768u, L'\0');
        name.resize(GetModuleFileNameW(menu, name.data(), static_cast<DWORD>(name.size())));
        const auto file = std::filesystem::path(name).parent_path() / L"Kerosene" / L"settings.ini";
        std::error_code error;
        const auto written = std::filesystem::last_write_time(file, error);
        if (read_ && (error || written == written_))
            return;
        std::string text;
        if (!error) {
            std::ifstream in(file, std::ios::binary);
            if (!in)
                return;
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        settings_ = parse_kerosene_pad_combos(text); // no file: its defaults
        written_ = written;
        read_ = !error;
    }
    void tell()
    {
        PadComboSettings all = settings_;
        if (GetModuleHandleW(L"ViceMenu.asi") != nullptr)
            all.combos.push_back(kViceMenuCombo);
        send(all);
    }
    static void send(const PadComboSettings& all) noexcept
    {
        using GuardFn = void(WINAPI*)(DWORD, const std::uint32_t*, DWORD, DWORD);
        const HMODULE proxy = GetModuleHandleW(L"xinput1_4.dll");
        const auto guard = proxy != nullptr ? reinterpret_cast<GuardFn>(reinterpret_cast<void*>(
                                                  GetProcAddress(proxy, "vise_xinput_guard_pad_combos")))
                                            : nullptr;
        if (guard != nullptr)
            guard(1u, all.combos.data(), static_cast<DWORD>(all.combos.size()), all.window_ms);
    }

    PadComboSettings settings_;
    std::filesystem::file_time_type written_{};
    bool read_ = false;
};

// The game's window comes late, and a splash window on another thread may come first.
void watch() noexcept
{
    HHOOK hook = nullptr;
    DWORD hooked = 0;
    MenuCombos combos;
    do {
        combos.update();
        const DWORD thread = game_window_thread();
        if (thread != 0u && thread != hooked) {
            if (hook != nullptr)
                (void)UnhookWindowsHookEx(hook);
            hook = SetWindowsHookExW(WH_GETMESSAGE, &before_dispatch, nullptr, thread);
            hooked = hook != nullptr ? thread : 0u;
        }
    } while (WaitForSingleObject(g_stop, 500) == WAIT_TIMEOUT);
    combos.clear();
    if (hook != nullptr)
        (void)UnhookWindowsHookEx(hook);
}

} // namespace

void capture_runner_keys(bool on) noexcept
{
    if (on)
        patch_runner();
    g_captured.store(on, std::memory_order_release);
}

void block_runner_keys_briefly() noexcept
{
    patch_runner();
    g_blocked_until.store(GetTickCount64() + kScriptKeyBlockMs, std::memory_order_release);
}

bool RunnerKeyFilter::start()
{
    std::scoped_lock lock(g_watch_mutex);
    if (g_watcher.joinable())
        return true;
    const HMODULE library = native_mode_library();
    if (library == nullptr)
        return false;
    g_native_slots = find_key_slots(library);
    if (g_native_slots.count == 0u)
        return false;
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_stop == nullptr)
        return false;
    try {
        g_watcher = std::thread(&watch);
    } catch (...) {
        (void)CloseHandle(g_stop);
        g_stop = nullptr;
        return false;
    }
    return true;
}

void RunnerKeyFilter::stop() noexcept
{
    {
        std::scoped_lock lock(g_watch_mutex);
        if (g_watcher.joinable()) {
            (void)SetEvent(g_stop);
            g_watcher.join();
            (void)CloseHandle(g_stop);
            g_stop = nullptr;
        }
    }
    unpatch_runner();
}

} // namespace vise::core

#else

namespace vise::core {

void capture_runner_keys(bool) noexcept {}
void block_runner_keys_briefly() noexcept {}
bool RunnerKeyFilter::start() { return false; }
void RunnerKeyFilter::stop() noexcept {}

} // namespace vise::core

#endif
