#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vise::core {

// The pad combos Kerosene is set to, from its settings.ini, as XInput buttons.
struct PadComboSettings {
    std::vector<std::uint32_t> combos;
    std::uint32_t window_ms = 150;
};

namespace pad_combo_detail {

[[nodiscard]] constexpr char lower(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] constexpr std::string_view trim(std::string_view text) noexcept
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
        text.remove_suffix(1);
    return text;
}

[[nodiscard]] constexpr bool same(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (lower(a[i]) != lower(b[i]))
            return false;
    }
    return true;
}

// 0: not a pad button, or a trigger, which is no button to the game.
[[nodiscard]] constexpr std::uint32_t button(std::string_view name) noexcept
{
    constexpr struct { std::string_view name; std::uint32_t bit; } names[] = {
        {"LB", 0x0100u}, {"RB", 0x0200u}, {"LS", 0x0040u}, {"RS", 0x0080u}, {"View", 0x0020u},
        {"Menu", 0x0010u}, {"A", 0x1000u}, {"B", 0x2000u}, {"X", 0x4000u}, {"Y", 0x8000u},
        {"Up", 0x0001u}, {"Down", 0x0002u}, {"Left", 0x0004u}, {"Right", 0x0008u},
    };
    for (const auto& entry : names) {
        if (same(name, entry.name))
            return entry.bit;
    }
    return 0u;
}

// "RB+Left"; 0 for anything else.
[[nodiscard]] constexpr std::uint32_t combo(std::string_view text) noexcept
{
    const std::size_t plus = text.find('+');
    if (plus == std::string_view::npos)
        return 0u;
    const std::uint32_t first = button(trim(text.substr(0, plus)));
    const std::uint32_t second = button(trim(text.substr(plus + 1)));
    return first != 0u && second != 0u && first != second ? first | second : 0u;
}

} // namespace pad_combo_detail

inline constexpr std::uint32_t kKeroseneMenuCombo = 0x0204u; // RB + d-pad left
inline constexpr std::uint32_t kViceMenuCombo = 0x0208u;     // RB + d-pad right

[[nodiscard]] inline PadComboSettings parse_kerosene_pad_combos(std::string_view text)
{
    namespace detail = pad_combo_detail;
    PadComboSettings out;
    bool menu_set = false;
    bool pads = true;
    const auto add = [&out](std::uint32_t combo) {
        if (combo != 0u && std::find(out.combos.begin(), out.combos.end(), combo) == out.combos.end())
            out.combos.push_back(combo);
    };
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        const std::string_view line = detail::trim(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        const std::size_t equals = line.find('=');
        if (line.empty() || line.front() == '#' || line.front() == ';' || equals == std::string_view::npos)
            continue;
        const std::string_view key = detail::trim(line.substr(0, equals));
        std::string_view value = detail::trim(line.substr(equals + 1));
        if (detail::same(key, "pad_input") || detail::same(key, "pad_combo_window")) {
            int number = 0;
            if (std::from_chars(value.data(), value.data() + value.size(), number).ec != std::errc{})
                continue;
            if (detail::same(key, "pad_input"))
                pads = number != 0;
            else
                out.window_ms = static_cast<std::uint32_t>(std::clamp(number, 0, 400));
            continue;
        }
        // "RB+Left", or with a key before it: "Ctrl+F6|RB+Left".
        while (!value.empty()) {
            const std::size_t bar = value.find('|');
            const std::string_view part = detail::trim(value.substr(0, bar));
            value.remove_prefix(bar == std::string_view::npos ? value.size() : bar + 1);
            add(detail::combo(part));
            // Something of its own, a trigger combo too, replaces the automatic one.
            if (detail::same(key, "menu_pad") && !part.empty() && !detail::same(part, "auto") &&
                !detail::same(part, "none") && part.find('+') != std::string_view::npos)
                menu_set = true;
        }
    }
    if (!menu_set)
        add(kKeroseneMenuCombo);
    if (!pads || out.window_ms == 0u)
        out.combos.clear();
    return out;
}

} // namespace vise::core
