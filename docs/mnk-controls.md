# PC Mouse & Keyboard Controls (`vise-mnk.asi`)

`vise-mnk.asi` is VISE's built-in, zero-setup PC Mouse & Keyboard plugin for offline single-player GTA VI (`1.0.2.1`). It ships enabled by default in the Windows runner bundle so you can play immediately with a keyboard and mouse — and seamlessly switch to a physical Xbox, PlayStation, or generic gamepad at any time.

---

## Why It Works Across Every Runner Fork

Different GTA VI `1.0.2.1` compatibility runners poll controllers through different input backends. `vise-mnk.asi` drives **both** standard paths automatically with zero code hooks and zero external drivers:

- **Native `SDL3.dll` Virtual Gamepad Bridge (`Sdl3VirtualBridge`)** — Watches for an already-loaded `SDL3.dll` once the runner initializes `SDL_INIT_GAMEPAD`, then attaches a native `"VISE Virtual Controller"` (`SDL_AttachVirtualJoystick`) with 6 axes and 15 buttons. It never loads `SDL3.dll` itself if the runner does not use SDL3.
- **Slot-0 `xinput1_4.dll` Virtual Gamepad Bridge (`XInputVirtualBridge`)** — Connects directly to VISE's `xinput1_4.dll` proxy exports (`vise_xinput_set_virtual_pad`) and feeds a standard 12-byte `XINPUT_GAMEPAD` state into XInput Slot 0.

Because both bridges run side-by-side automatically from a dedicated 125 Hz (`8 ms`) Win32 Raw Input (`WM_INPUT`) thread, `vise-mnk.asi` works out of the box across **LARP**, **CNF-Larp**, **LARPSLOP**, **GIMZZY**, **Vesper**, **VIctory / ReVIctory**, **Darner**, **Foxhound**, and **Ocean Drive**.

---

## The `X` QTE Fix

On older keyboard-to-controller workarounds, pressing `X` often collided with shoot/trigger inputs or failed Quick-Time Events (such as gun-struggle prompts).

In `vise-mnk.asi`, **`X` (and `Space`) maps strictly to Xbox `X` (`0x4000`)** for Quick-Time Events, Jump, Vault, and Interact — and **never** activates Right Trigger. Shooting and accelerating are bound exclusively to `LMB`.

---

## Keybind Reference

### Movement & Camera

| Action | Key / Input | Virtual Gamepad | Notes |
| :--- | :--- | :--- | :--- |
| **Move / Steer** | `W` `A` `S` `D` | Left Stick | Diagonal vectors normalized (`1/sqrt(2)`) |
| **Walk Modifier** | Hold `Left Alt` | Left Stick scaled | Scales stick magnitude by `walk_scale` (default `0.45`) |
| **Toggle Mouse Look Lock** | `F2` | — | Locks cursor to game window and maps raw mouse movement to Right Stick |
| **Look / Aim** | `Mouse Move` | Right Stick | Active while Mouse Look Lock is ON; uses ADS multiplier while holding `RMB` |
| **Keyboard Camera Fallback** | `I` `J` `K` `L` | Right Stick | Works anytime mouse look is unlocked or stationary |

### Combat, Driving & Face Buttons

| Action | Key / Input | Virtual Gamepad | Notes |
| :--- | :--- | :--- | :--- |
| **Shoot / Accelerate** | `LMB` | Right Trigger (`RT`) | Full analog trigger (`255`) |
| **Aim (ADS) / Brake & Reverse** | `RMB` | Left Trigger (`LT`) | Applies `aim_sens_mult` (default `0.60`) to mouse look while held |
| **QTE / Jump / Vault / Interact** | `X` or `Space` | `X` (`0x4000`) | **QTE fix:** never triggers `RT` / gun fire |
| **Sprint / Confirm** | `Shift` (`L`/`R`) or `Enter` | `A` (`0x1000`) | — |
| **Reload / Melee / Back** | `R` or `Backspace` | `B` (`0x2000`) | — |
| **Enter / Exit Vehicle** | `F` | `Y` (`0x8000`) | — |

### Bumpers, Stick Clicks, D-Pad & Menu

| Action | Key / Input | Virtual Gamepad | Notes |
| :--- | :--- | :--- | :--- |
| **Weapon Wheel / Drive-By** | `Tab` | `LB` (Left Bumper) | — |
| **Cover / Handbrake** | `Q` | `RB` (Right Bumper) | — |
| **Crouch / Stealth / Horn** | `Left Ctrl` | `L3` (Left Stick Click) | — |
| **Look Behind / Zoom** | `C` or `MMB` | `R3` (Right Stick Click) | — |
| **Phone / D-Pad Up** | `Up Arrow` | `D-Pad Up` | — |
| **Minimap / Character Wheel** | `Down Arrow` or `Z` | `D-Pad Down` | — |
| **D-Pad Left** | `Left Arrow` | `D-Pad Left` | — |
| **Context Action / Headlights** | `Right Arrow` or `E` | `D-Pad Right` | — |
| **Change Camera View** | `V` | `Back` / `View` | — |
| **Pause Menu** | `Esc` or `P` | `Start` / `Menu` | — |
| **Optional Scroll Wheel** | `Wheel Up` / `Wheel Down` | `D-Pad Up` / `D-Pad Down` | **OFF by default** (`48 ms` pulse when enabled in menu or INI) |

> [!TIP]
> When Mouse Look Lock (`F2`) is **OFF**, `LMB`, `RMB`, `MMB`, and scroll wheel only fire while your cursor is inside the game window's client area, so clicking outside the window will not trigger accidental shots.

---

## Automatic Controller Priority & Safety Behavior

`vise-mnk.asi` manages cursor locking and controller handoffs automatically:

- **Seamless Yield to Physical Controllers:** As soon as a physical **Xbox**, **PS4 (DualShock 4)**, **PS5 (DualSense)**, or other XInput/SDL3 controller is detected (XInput Slot 0 or any non-virtual SDL3 gamepad), `vise-mnk` immediately unlocks the cursor, clears its virtual pad state, and detaches both virtual bridges so your hardware controller takes full priority with zero double-input. Unplugging the controller hands control back to Mouse & Keyboard automatically.
- **Automatic Suppression on `F4` Menu Open:** Opening VISE Menu (`F4` or `Insert`) activates VISE's input suppression mask; `vise-mnk` immediately unlocks the cursor and stops sending gameplay buttons while you navigate the trainer.
- **Automatic Unlock on `Alt-Tab`:** Losing window focus immediately releases `ClipCursor` and zeroes all virtual axes/buttons so your cursor is never trapped on the desktop.

---

## For Plugin Authors: The XInput Proxy's Virtual Pad

Any plugin can drive the slot-0 virtual pad through `plugins/vise-mnk/src/xinput_bridge.hpp` (`XInputVirtualBridge`) or the proxy's exports directly. By default a real controller on slot 0 wins and the virtual pad only fills an empty slot, which is why `vise-mnk` steps aside when a pad is plugged in. On runners without `SDL3.dll` that means keyboard input is dropped while a controller is connected. A plugin that wants both at once can opt in to merge mode:

| `xinput1_4.dll` export | Bridge method | What it does |
| :--- | :--- | :--- |
| `vise_xinput_set_virtual_pad(pad, enabled)` | `set_virtual_pad(pad, enabled)` | Sets or clears the virtual pad on slot 0. |
| `vise_xinput_set_virtual_pad_mode(mode)` | `set_virtual_pad_merge(merge)` | `0` (default): the real pad wins. `1`: merge, while a real pad is on slot 0 the game reads both, with buttons ORed, the stronger of each trigger, and sticks added and clamped. Returns `0` for an unknown mode. The bridge remembers the request, applies it again on `attach()`, and puts the proxy back to `0` on `detach()`. |
| `vise_xinput_get_virtual_pad_mode()` | — | The current mode. |
| `vise_xinput_get_raw_state(slot, state)` | `get_raw_state(slot, out)` | The real pad on a slot, without the virtual pad or the menu's suppress mask, so plugins don't have to load the system `xinput1_4.dll` themselves. |
| `vise_xinput_has_physical_pad(slot)` | `has_physical_pad(slot)` | Whether a real pad answered on that slot in the last 2 s. |
| `vise_xinput_get_suppress_mask()` | `suppress_mask()` | Buttons VISE Menu holds back from the game while it is open. |
| `vise_xinput_get_all_suppress_masks()` | — | The same together with what compat menus (ViceHook) hold back. |
| `vise_xinput_guard_pad_combos(owner, combos, count, window_ms)` | — | Native-mode runners only: holds back the first button of a menu's pad combo until it is clear whether the combo follows. Used by VISE Menu and `vise_core`. |

The menu's suppress mask applies to the merged result too. `vise-mnk` itself keeps the default and still yields to a physical controller.

---

## Tuning Live In-Game (`vise-menu.asi`)

Press **`F4`** (or **`Insert`**) in-game and open:

**`Extensions & Custom Menus` -> `PC Mouse & Keyboard (vise-mnk)`**

Every setting you change in the menu is applied live and **auto-saved to `plugins/vise-mnk.ini`**:

| Menu Row | Behavior |
| :--- | :--- |
| **`Status: <backend> \| Look: ON/OFF`** | Read-only live backend indicator (`SDL3 x.y.z + XInput`, `XInput`, `Physical Controller Active`, or `Standby`). Press `Enter` to dump full diagnostics to `vise.log`. |
| **`Enable PC Mouse & Keyboard`** | Master on/off toggle (auto-saves). |
| **`Mouse Look Lock [F2]`** | Same toggle as pressing `F2` in gameplay. |
| **`Mouse Sensitivity: X.XX (+0.15)` / `(-0.15)`** | Tunes hip-fire look speed (`0.10` – `5.00`, auto-saves). |
| **`Aim Sensitivity (RMB): X.XX (+0.05)` / `(-0.05)`** | Tunes ADS sensitivity multiplier while holding `RMB` (`0.15` – `1.50`, auto-saves). |
| **`Deadzone Comp: X.XX (+0.02)` / `(-0.02)`** | Tunes right-stick inner deadzone compensation (`0.00` – `0.35`, auto-saves). |
| **`Invert Y Axis`** | Inverts vertical mouse look (auto-saves). |
| **`Mouse Wheel -> D-Pad Up/Down`** | Opt-in scroll wheel D-Pad pulse toggle (OFF by default so scrolling does not open the phone; auto-saves). |
| **`Reset Defaults`** | Restores all settings to defaults (`sensitivity = 1.00`, `aim_sens_mult = 0.60`, `deadzone_comp = 0.14`, etc.) and saves `vise-mnk.ini`. |

---

## Configuration Reference (`plugins/vise-mnk.ini`)

`vise-mnk.asi` reads `plugins/vise-mnk.ini` on startup (and falls back to `<runner_dir>/vise-mnk.ini` if not present in `plugins/`). Booleans accept `1`/`0`, `true`/`false`, `yes`/`no`, or `on`/`off`; comments start with `#` or `;`. Out-of-range numeric values are clamped automatically.

```ini
# VISE Universal PC Mouse & Keyboard Plugin (vise-mnk.asi)
[vise-mnk]
enabled = 1
mouse_look_on_start = 0
sensitivity = 1.00
aim_sens_mult = 0.60
deadzone_comp = 0.14
mouse_smoothing = 0.35
invert_y = 0
walk_scale = 0.45
mouse_wheel_enabled = 0
```

| Key | Alias | Default | Valid Range | Description |
| :--- | :--- | :---: | :---: | :--- |
| `enabled` | — | `1` (`true`) | `0` / `1` | Master toggle for virtual gamepad injection. |
| `mouse_look_on_start` | — | `0` (`false`) | `0` / `1` | If `1`, starts with Mouse Look Lock active immediately on boot without pressing `F2`. |
| `sensitivity` | — | `1.00` | `0.10` – `5.00` | Base hip-fire mouse look sensitivity. |
| `aim_sens_mult` | `aim_sensitivity` | `0.60` | `0.15` – `1.50` | Sensitivity multiplier applied while holding `RMB` (Aim Down Sights). |
| `deadzone_comp` | — | `0.14` | `0.00` – `0.35` | Remaps non-zero right-stick movement above the console inner deadzone so micro-aim feels responsive while stationary input stays exact `(0, 0)` with zero drift. |
| `mouse_smoothing` | — | `0.35` | `0.00` – `0.80` | Exponential smoothing bridging 125 Hz raw mouse polls across 20–30 FPS frames. Attack from rest and direction reversals stay zero-latency, and idle decay hard-stops after `32 ms` (4 ticks) to prevent drift. |
| `invert_y` | — | `0` (`false`) | `0` / `1` | Inverts vertical mouse look axis. |
| `walk_scale` | — | `0.45` | `0.20` – `0.80` | Left-stick deflection multiplier while holding `Left Alt`. |
| `mouse_wheel_enabled` | `wheel_dpad` | `0` (`false`) | `0` / `1` | Maps mouse wheel up/down to `48 ms` D-Pad Up / D-Pad Down pulses. Off by default to prevent accidental phone opening. |

---

## Verifying `vise-mnk.asi` in `vise.log`

After launching the game, check `vise.log` next to your runner `.exe`. Healthy startup lines look like:

```text
[vise-mnk] active: universal PC MnK -> virtual XInput/SDL3 gamepad (enabled=on, sens=1.00, aim_mult=0.60, dz=0.14, invert_y=off, F2=Mouse Look, X=Xbox X QTE fix)
[vise-mnk] SDL3 bridge attached (SDL 3.x.y)
[vise-mnk] registered submenu inside vise-menu Extensions
```

If you want a full live snapshot at any time, open **`F4` -> `Extensions & Custom Menus` -> `PC Mouse & Keyboard (vise-mnk)`** and press **`Enter`** on the top **`Status:`** row to write `[vise-mnk] status: ...` to `vise.log`.
