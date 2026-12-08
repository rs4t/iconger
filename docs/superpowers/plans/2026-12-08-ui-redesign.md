# UI redesign Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Calm "ink" palette with dark/light themes, Geist font, taskbar-first Pinned page, and cleaner Restore and Settings pages.

**Architecture:** The colour names in `src/ui/theme.h` stay as they are but become mutable globals filled by `theme::SetDark(bool)`, so the ~10 files that use them need no call-site changes. The page layouts are rewritten in their own `app_*.cpp` files and reuse the existing `ui::` widgets and `anim::` helpers.

**Tech Stack:** C++17, Dear ImGui 1.92 (DX11), CMake + MSVC, Lucide icon font, Geist TTF (`geist@1.9.2`).

**Spec:** `docs/superpowers/specs/2026-12-08-ui-redesign-design.md`

## Global Constraints

- Hex values exactly as in the spec's palette table.
- Theme setting: `theme` in settings.ini, values `system` | `light` | `dark`, default `system`.
- System theme = `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme` (DWORD, 0 = dark). Follow `WM_SETTINGCHANGE` with lParam "ImmersiveColorSet".
- Geist from `https://cdn.jsdelivr.net/npm/geist@1.9.2/dist/fonts/geist-sans/Geist-{Regular,SemiBold,Bold}.ttf`, pinned by SHA256, embedded as RCDATA 1003-1005.
- Keep all existing behaviour, keyboard shortcuts (except Ctrl+F on Pinned) and animations.
- Don't push to master; the user tests first. Install the build to `C:\Users\egg\stuff\apps\iconger.exe`.

## Review Focus

- Light theme on dialogs, toasts, tooltips and the welcome / What's new screens: no dark-only hardcoded colours left (white knobs on white, `IM_COL32(32,32,32)` taskbar).
- More pins than fit across the taskbar strip: still reachable (sideways scroll).
- An app that is both a leftover and being edited (opened before the redesign or via `--open`): the editor must not crash when it isn't in the strip.
- No pins at all: the empty state still shows the "pin an app" hint.
- Switching theme while a modal is open: no crash, colours update next frame.

---

### Task 1: Runtime palette + theme setting
**Files:** `src/ui/theme.h`, `src/ui/theme.cpp`, `src/settings.h`, `src/settings.cpp`, `src/main.cpp`, `src/app.cpp`, `src/app_settings.cpp`, `tests/test_main.cpp`
- [ ] Tokens become `inline ImU32` globals; `void SetDark(bool dark)` fills them from the two palettes; `bool IsDark()`; `ImU32 TaskbarBg`, `experimental`/`experimentalSoft` added (`violet`/`violetSoft` alias them).
- [ ] `ApplyStyle` reads the current tokens; `bgColorRef` → `unsigned long BgColorRef()`.
- [ ] `Settings::theme` (`std::wstring`, default `L"system"`), load/save; test round-trip in `tests/test_main.cpp`.
- [ ] `bool SystemUsesDarkTheme()` (registry) in theme.cpp; `App::ApplyTheme()` sets the palette, the ImGui style, DWM dark mode + border colour, and the clear colour; called on Init, on Settings change and on `WM_SETTINGCHANGE`.
- [ ] Build, run tests: `cmake --build build --config Release && ctest --test-dir build -C Release`.

### Task 2: Geist font
**Files:** `CMakeLists.txt`, `src/iconger.rc.in`, `src/ui/theme.cpp`
- [ ] Download the three TTFs with pinned hashes, RCDATA 1003/1004/1005.
- [ ] `LoadFonts`: Geist from the resource first, then Segoe UI merged as a fallback, then Lucide, then CJK.

### Task 3: Shell + widgets restyle
**Files:** `src/app_shell.cpp`, `src/ui/widgets.cpp`, `src/app_internal.h`
- [ ] Flat window (no inset panel; 1px divider after the sidebar); sidebar highlight `elevated` fill, accent icon, no edge bar.
- [ ] Widgets: toggle knob `onPrimary`/`text2`, slider knob uses `text` with a border in light mode, card radius 12.

### Task 4: Pinned page = taskbar strip + editor below
**Files:** `src/app_pinned.cpp`, `src/app_editor.cpp`, `src/app.h`, `src/app_shell.cpp`
- [ ] `void App::DrawTaskbarStrip(float width)` replaces `DrawAppCard` and the grid: Start glyph, live pins, then running unpinned apps; purple dot; running underline; selected slot + animated accent underline; candidate icon + hop in the selected slot; tooltip with name / "Custom icon"; sideways scroll when it overflows.
- [ ] Under the strip: leftovers line (opens `m_openCleanup`) + legend.
- [ ] Empty area when nothing is selected; the editor below the strip when `m_editing >= 0`; clicking the selected app or pressing Esc closes it.
- [ ] Editor: no back button, no badges row; name + short experimental note; drop the small `DrawTaskbarPreview` from the preview card; remove the search field + Ctrl+F.

### Task 5: Restore page
**Files:** `src/app_restore.cpp`, `src/app.h`
- [ ] Search field (`m_restoreSearch[128]`), one card with dividers, now → original thumbnails (original icon loaded once and cached in `m_origIcons` keyed by backup key), experimental subtitle in periwinkle, Restore / Forget buttons.

### Task 6: Settings page
**Files:** `src/app_settings.cpp`, `src/ui/widgets.h/.cpp`
- [ ] Group label + card rows (64px): Appearance (Theme segmented), Icons, Experimental, Startup and updates, Icon not updating?, Your setup, footer links.

### Task 7: Verify + install locally
- [ ] Build, tests, screenshots of every page in both themes.
- [ ] Bump version to 0.12.0, add release notes; README later.
- [ ] Replace `C:\Users\egg\stuff\apps\iconger.exe` (quit the running one first). No push.
