// Keys hidden from a native-mode runner's poll must not reach it as window messages either.
#include <vise/pad_combos.hpp>
#include <vise/runner_key_filter.hpp>

#include <cstdio>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

using namespace vise::core;

namespace {
int failures = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

void test_rules()
{
    check(key_press_is_hidden('W', true, false, false), "down, but the runner is told up: hidden");
    check(!key_press_is_hidden('W', true, true, true), "a key the menu leaves alone still plays");
    check(!key_press_is_hidden(0x26, true, true, false), "no menu: the arrow is the game's");
    check(key_press_is_hidden(0x26, false, false, true), "a quick arrow tap belongs to the open menu");
    check(!key_press_is_hidden(0x26, false, false, false), "a quick tap without a menu is the game's");
    check(!key_press_is_hidden('W', false, false, true), "a quick tap of another key is the game's");

    constexpr std::int64_t press = 0x00110001;
    check(!key_message_repeats(press), "a first press");
    check((mark_hidden_press(press) & kKeyRepeatBit) != 0, "the runner takes it for a repeat");
    check(!key_message_repeats(mark_hidden_press(press)), "VISE still knows it as a first press");
    check(mark_hidden_press(press | kKeyRepeatBit) == (press | kKeyRepeatBit), "a repeat stays as it is");
    check(key_message_repeats(mark_hidden_press(press | kKeyRepeatBit)), "and reads as one");
}

void test_pad_combo_settings()
{
    using Combos = std::vector<std::uint32_t>;
    check(parse_kerosene_pad_combos("").combos == Combos{0x0204u}, "no settings: RB + Left");
    check(parse_kerosene_pad_combos("").window_ms == 150u, "and its 150 ms");
    const auto set = parse_kerosene_pad_combos(
        "# menu_pad=LB+A\r\nmenu_pad = LB+RB\r\nclean_pad=none\r\nbind_1=Ctrl+F6|rb + y|1|0|Player\r\npad_combo_window=200\r\n");
    check(set.combos == Combos{0x0300u, 0x8200u}, "picked combos, and a key binding's");
    check(set.window_ms == 200u, "the window");
    check(parse_kerosene_pad_combos("menu_pad=auto\nclean_pad=LB+Down").combos == Combos{0x0102u, 0x0204u},
          "auto is RB + Left");
    check(parse_kerosene_pad_combos("menu_pad=LB+LT").combos.empty(), "a trigger's combo is not guarded");
    check(parse_kerosene_pad_combos("pad_input=0").combos.empty(), "pads off: nothing is delayed");
    check(parse_kerosene_pad_combos("pad_combo_window=0").combos.empty(), "guard off");
}

#ifdef _WIN32
LPARAM g_last = 0;
int g_downs = 0;

LRESULT CALLBACK window_procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_KEYDOWN) {
        g_last = lparam;
        ++g_downs;
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void pump()
{
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0u, 0u, PM_REMOVE))
        DispatchMessageW(&message);
}

LPARAM press(HWND window, WPARAM vk)
{
    g_last = 0;
    PostMessageW(window, WM_KEYDOWN, vk, 0x00110001);
    pump();
    return g_last;
}

void set_key(WORD vk, bool down)
{
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.dwFlags = down ? 0u : KEYEVENTF_KEYUP;
    (void)SendInput(1u, &input, sizeof(input));
    pump();
}

void test_window()
{
    RunnerKeyFilter filter;
    check(!filter.start(), "not a native-mode process: nothing starts");
    const HMODULE library = LoadLibraryW(L"darner_native.dll");
    check(library != nullptr, "the stand-in library loads");
    if (library == nullptr)
        return;
    using PollFn = SHORT(WINAPI*)(int);
    const auto poll = reinterpret_cast<PollFn>(reinterpret_cast<void*>(GetProcAddress(library, "poll_async")));

    WNDCLASSW type{};
    type.lpfnWndProc = &window_procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ViseRunnerKeyFilterTest";
    RegisterClassW(&type);
    const HWND window = CreateWindowExW(0u, type.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64,
                                        nullptr, nullptr, type.hInstance, nullptr);
    if (window == nullptr) {
        std::puts("runner_key_filter_tests: no desktop, window part skipped");
        return;
    }
    SetForegroundWindow(window);
    SetFocus(window);
    pump();
    check(filter.start(), "starts in a native-mode process");
    for (int i = 0; i < 20; ++i) { // until the watcher found the window
        Sleep(50);
        pump();
    }

    set_key('G', true);
    if ((GetAsyncKeyState('G') & 0x8000) == 0) {
        std::puts("runner_key_filter_tests: no key input here, window part skipped");
    } else {
        check(poll('G') < 0, "the runner sees the key");
        check((press(window, 'G') & kKeyRepeatBit) == 0, "a key nobody hides stays a press");

        capture_runner_keys(true);
        check(poll('G') == 0, "captured: the poll says up");
        const int before = g_downs;
        const LPARAM hidden = press(window, 'G');
        check(g_downs == before + 1, "the window still gets the message");
        check((hidden & kKeyRepeatBit) != 0, "but the runner takes it for a repeat");
        check(!key_message_repeats(hidden), "VISE knows it for a press");

        capture_runner_keys(false);
        check(poll('G') < 0, "released: the poll says down again");
        check((press(window, 'G') & kKeyRepeatBit) == 0, "and its message is a press again");

        block_runner_keys_briefly();
        check(poll('G') == 0, "a script's block hides it");
        Sleep(static_cast<DWORD>(kScriptKeyBlockMs) + 60u);
        check(poll('G') < 0, "and ends by itself");
        capture_runner_keys(true);
        filter.stop();
        check(poll('G') < 0, "stop puts the import back");
        check((press(window, 'G') & kKeyRepeatBit) == 0, "and leaves the messages alone");
        std::puts("runner_key_filter_tests: window part ran");
    }
    set_key('G', false);
    filter.stop();
    DestroyWindow(window);
}
#endif
} // namespace

int main()
{
    test_rules();
    test_pad_combo_settings();
#ifdef _WIN32
    test_window();
#endif
    return failures == 0 ? 0 : 1;
}
