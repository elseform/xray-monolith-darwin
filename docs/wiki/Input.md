# Input

Darwin talks to macOS directly instead of through SDL or GLFW. Mouse look
reads raw physical motion, every Mac modifier key can be bound, and an
optional mode makes the top row send F1–F12 while you play.

## Event loop

The window layer uses AppKit directly. The engine loop stays on the main
thread and polls AppKit events each frame and between level-load steps. A
lighter poll during long loading steps keeps the window responsive without
handling input midway through a load. Events go into a queue that the
engine's input system reads with its usual press, release, hold and move
callbacks.

## Mouse

Darwin uses `GCMouse` (`DARWIN_RAW_MOUSE=1`) by default. To switch to AppKit
pointer motion, set `DARWIN_RAW_MOUSE=0` in the process environment or under
**Debug → Environment Overrides** (applies on the next game start).

- **GCMouse** (`1`, default): raw physical motion. One raw unit is one engine motion
  unit, with fractions carried between frames. Without a `GCMouse` device it
  falls back to AppKit until the device reconnects.
- **AppKit** (`0`): pointer motion with macOS pointer scaling.

Sensitivity differs between the two. Menus, the inventory and the console move
a virtual cursor with the same motion, so the feel doesn't change when a menu
opens. On capture the system cursor is centered in the game view and hidden.
Losing focus or minimizing releases the mouse and clears held keys and pending
motion.

## Keyboard

Keys map from macOS key codes to DirectInput codes, so existing bindings work:

| Mac key | Game key |
| --- | --- |
| Left Command | Left Alt (`DIK_LMENU`), the game's usual Alt binding |
| Left Option | Left Windows (`DIK_LWIN`) |
| Right Command | Right Windows (`DIK_RWIN`) |
| Right Option | Right Alt (`DIK_RMENU`) |
| Left and right Control | Left and right Control |

All six bind separately and show Mac names in the bindings menu. Command
shortcuts reach the game while it has focus; Command-Tab stays with macOS. Key
repeat doesn't create extra presses. Text input goes through the current
keyboard layout to CP1251 for the game and to ImGui for F11. Wheel notches
keep DirectInput's 120 units.

## Function-row mode

**Use media keys as F-row keys** in launcher **Settings → Input**
(`DARWIN_FUNCTION_KEYS=1`) makes the top row send F1–F12 while the game
window has focus.

- The helper runs in its own process group, so it restores the mode even if
  the game is killed.
- Two game instances don't fight over the mode, and restoring skips the write
  if another app has changed it since.
- Killing the helper itself, or shutting down during play, can leave the
  standard F-row on until you change it in System Settings or log in again.

With Accessibility permission, the game also suspends macOS shortcuts such as
Spotlight while focused; accessibility shortcuts stay. Grant it in **System
Settings → Privacy & Security → Accessibility**; the game never prompts.
