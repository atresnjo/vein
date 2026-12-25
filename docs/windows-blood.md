# Windows: what the Blood side expects

[Vein on Windows](windows.md) says how the Windows host is made. This page says what the Blood packages count on, so that the parts
of the host agree with them. Where it says nothing, Windows does what the Mac's host does.

## Platform

The environment's platform word (byte 28) is 1 for the Mac, 2 for iOS and **3 for Windows** (`Platform.code`). Then
`env.platform` is `.Windows`.

- `env.platform.desktop()` is true on the Mac and Windows: windows, a mouse, a keyboard. Pointer events, hover, focus,
  overlays in windows of their own, sheets, `View.menu` asked for with `EV_MENU`, and `View.slides` work as on the Mac.
- `env.platform.body()` is the size of text whose `Font.size` is 0: **14** on Windows (Segoe UI Variable Text; 13 on the
  Mac, 17 on iOS). Code is Cascadia Mono, and Consolas where that is missing.
- Byte 56 is the language the app shows, for the words Blood writes itself (`Env.own`, vein/own.blood): 0 English,
  1 Japanese, 2 Simplified and 3 Traditional Chinese, 4 Korean, 5 German, 6 French, 7 Spanish, 8 Portuguese, 9 Russian,
  10 Italian. It is chosen as for the Mac's own words (docs/translations.md), and `EV_ENV` comes when it changes. The Mac
  does not send it.
- `env.text_scale` is the user's text size from Settings > Accessibility, 1 to 2.25. It reaches the host with each text
  that has a `Type` (its `scale`), as on iOS; the host multiplies sizes by that and by nothing else.
- A field is 32 high, a button 32, a switch 40 by 20, segments 32, and an area has 11 and 6 around its text
  (`vein/layout.blood`, `vein/input.blood`).

## Title bar and safe area

The content goes under the title bar, as on the Mac. The host draws the three window buttons over it, at the right in
every direction of writing, because Windows shows its snap layouts only for a window that answers for them
(`HTMAXBUTTON`). `env.safe.t` is the title bar's height (32, or `desktop.Look.bar`, and at least 48 with a `native.toolbar` in it), `env.safe.r` the width of the buttons
(138 for three), `env.safe.l` is 0; in full screen all are 0. A node with `F_WINDOW_DRAG` is the caption (`HTCAPTION`).
`desktop.Lights.Hidden` takes the buttons away and `At` only counts on the Mac.

## Keys

A chord is written once for all platforms. On Windows the host reads it so:

| Written | Pressed |
|---|---|
| `cmd` | Ctrl |
| `ctrl` | Ctrl |
| `cmd` and `ctrl` together | Ctrl and Alt, so that `cmd+ctrl+c` does not become Copy |
| `alt`, `option` | Alt |
| `win` | the Windows key |
| `delete`, `forward` | Backspace, Del |
| `return`, `esc`, `f1` to `f12` and the others | the key of that name |

- What it answers with (`ON_KEY`, `ON_KEY_UP`) is the chord **as it was written**, `cmd+c` and not `ctrl+c`. Of two in a
  list that mean the same key the first counts. The same goes for the chords of `View.command` and `hotkey`.
- A letter is found by the key that types it; on a layout without Latin letters, by where it lies on the US one.
  Ctrl+Alt is not a chord while it types a character (AltGr).
- `vein.COMMAND` in the modifiers of taps and pointer events, and `CODE_COMMAND` in the code editor's, is Ctrl;
  `OPTION` is Alt. The host does not set `CODE_CONTROL`.
- Key events of the terminal and the code editor name the keys as Windows does: `ctrl`, `alt`, `shift`, never `cmd`.

### Code editor

The host has no table of its own, as the Mac's has in `host/shared/code.blood`. Facet 543 of an editor is a text of pairs
split by blanks, `ctrl+left 4+ ctrl+z 57 ..`: a chord, and the number event 6402 says for it. A `+` after the number
means that the chord with Shift added does the same and grows the selection, unless it is in the list itself. Held keys
repeat. The host keeps Ctrl+V and Shift+Insert (6408), and what types goes through 6403, Enter as a line break.

### Terminal

Event 6703 says a chord for every key that types nothing, with all its modifiers: `ctrl+left`, `alt+x`, `ctrl+alt+c`.
Ctrl+C copies (6708) while something is selected and is 6703 `ctrl+c` otherwise; Ctrl+Shift+C and Ctrl+Insert always
copy, Ctrl+V, Ctrl+Shift+V and Shift+Insert paste. AltGr types. Copying with Ctrl+C takes the selection away (an empty 6706), so that
the next one interrupts. Ctrl+Shift+A selects all (6707). Alt+F4, Alt+Space, Ctrl+Tab and what is held with the Windows key are
not the terminal's. Ctrl with a letter and Shift says the same as without Shift, as it has no other meaning to programs.
