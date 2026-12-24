#pragma once

// A menu that opens on two pad buttons (R1 + d-pad left) must not have the game act on the
// first one. A combo's button is held back when it goes down, until it is clear what it is:
//  - the other button follows within the window: a combo, the game gets neither until released;
//  - the window passes, or a button of no combo joins it: the game gets it from then on;
//  - it is let go first: the game gets the tap afterwards, just as long.
// These are Kerosene's own rules. It applies them to the game's GameInput, which a native-mode
// runner does not have.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace vise::xinput {

struct PadCombo {
    std::uint32_t buttons = 0u;  // the two buttons
    std::uint32_t delayed = 0u;  // those of them to hold back when they come first
};

class PadComboGuard {
public:
    static constexpr std::int64_t kShortestTapMs = 60;

    // Returns the buttons the game gets. `from_keyboard` is asked once when a guarded button
    // goes down: a key bound to that button is not part of a pad combo and is not delayed.
    template <std::size_t N, typename FromKeyboard>
    std::uint32_t step(std::uint32_t down, const std::array<PadCombo, N>& combos,
                       std::int64_t window_ms, std::int64_t now_ms, FromKeyboard&& from_keyboard)
    {
        const std::uint32_t fresh = down & ~before_;
        before_ = down;
        std::uint32_t guarded = 0u;
        std::uint32_t delayed = 0u;
        for (const PadCombo& combo : combos) {
            guarded |= combo.buttons;
            delayed |= combo.delayed & combo.buttons;
        }
        if (window_ms <= 0)
            guarded = 0u;

        const bool keyboard = (fresh & guarded) != 0u && from_keyboard();
        for (std::size_t i = 0u; i < bits_.size(); ++i) {
            const std::uint32_t bit = 1u << i;
            Bit& self = bits_[i];
            if ((guarded & bit) == 0u) {
                self = Bit{};
                continue;
            }
            if ((down & bit) == 0u) {
                if (self.state == State::waiting)
                    self.replay_until = now_ms + std::max(now_ms - self.since, kShortestTapMs);
                self.state = State::up;
            } else if ((fresh & bit) != 0u) {
                self.state = !keyboard && (delayed & bit) != 0u ? State::waiting : State::passed;
                self.since = now_ms;
            } else if (self.state == State::waiting && now_ms - self.since > window_ms) {
                self.state = State::passed;
            } else if (self.state == State::up) {
                self.state = State::passed; // held since before it was guarded
            }
        }
        if ((fresh & guarded) != 0u && !keyboard) {
            for (const PadCombo& combo : combos) {
                if (combo.buttons == 0u || (down & combo.buttons) != combo.buttons ||
                    (fresh & combo.buttons) == 0u)
                    continue;
                // The button that was there before must still be waiting.
                if ((in(State::waiting) & combo.buttons & ~fresh) != (combo.buttons & ~fresh))
                    continue;
                set(combo.buttons, State::combo);
            }
        }
        // Another button with a waiting one is the game's own two-button press (L1 + R1).
        if (fresh != 0u) {
            const std::uint32_t waiting = in(State::waiting);
            for (std::size_t i = 0u; i < bits_.size(); ++i) {
                const std::uint32_t bit = 1u << i;
                if ((waiting & bit) == 0u)
                    continue;
                std::uint32_t partners = bit;
                for (const PadCombo& combo : combos) {
                    if ((combo.buttons & bit) != 0u)
                        partners |= combo.buttons;
                }
                if ((fresh & ~partners) != 0u)
                    bits_[i].state = State::passed;
            }
        }

        std::uint32_t out = down & ~guarded;
        for (std::size_t i = 0u; i < bits_.size(); ++i) {
            const std::uint32_t bit = 1u << i;
            if ((guarded & bit) != 0u &&
                (bits_[i].state == State::passed ||
                 (bits_[i].state != State::combo && bits_[i].replay_until > now_ms)))
                out |= bit;
        }
        return out;
    }

private:
    enum class State : std::uint8_t { up, waiting, passed, combo };
    struct Bit {
        State state = State::up;
        std::int64_t since = 0;
        std::int64_t replay_until = 0;
    };

    [[nodiscard]] std::uint32_t in(State state) const noexcept
    {
        std::uint32_t out = 0u;
        for (std::size_t i = 0u; i < bits_.size(); ++i)
            out |= bits_[i].state == state ? 1u << i : 0u;
        return out;
    }
    void set(std::uint32_t buttons, State state) noexcept
    {
        for (std::size_t i = 0u; i < bits_.size(); ++i) {
            if ((buttons & (1u << i)) != 0u)
                bits_[i].state = state;
        }
    }

    std::array<Bit, 16> bits_{};
    std::uint32_t before_ = 0u;
};

} // namespace vise::xinput
