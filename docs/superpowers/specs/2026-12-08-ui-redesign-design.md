# UI redesign: calm theme, taskbar-first Pinned page

Date: 2026-12-08. Status: design approved in Penpot, waiting for approval of this doc.
Mockups: the project's Penpot file (link kept outside the repo). It has 9 boards: "Palette · calm ink", Pinned overview and editing, Restore and Settings, each in dark and light.

## Why

The animations and the overall structure work. The look feels a bit off: too many nested cards, a warm plum palette that reads heavy, and a Pinned page made of generic blocks that don't look like what you're changing. The goal is a calm, minimal, modern app. The Pinned page should show your actual taskbar and let you click the icon you want to change.

## Goals

- A calm palette with dark and light themes. The default follows the Windows app theme, and Settings can override it.
- Pinned page: a Windows 11-style taskbar at the top that stays there. Clicking an icon opens the editor below it.
- Unpinned running apps are marked with a small purple dot. Clicking one shows a short "experimental" note, with no big badge.
- Restore: one list with search, showing each icon as it is now → the icon it goes back to.
- Settings: grouped like Windows 11 settings, with a new Theme row.
- Geist as the UI font, the same as the website.

## Non-goals

- No new features beyond the Theme setting and Restore search.
- No logo change. The 2x2 tile logo and its orange tile stay.
- No change to how icons are applied, backed up or restored.
- No website redesign. The site keeps its current look.

## Anti-goals (this fails even if it works)

- Losing the animations, or making them feel slower.
- A generic "AI app" look, such as Tailwind blue, gradients or glow.
- A taskbar that doesn't look like the user's real taskbar: wrong order, or apps shown that Windows doesn't show.
- Any text or control failing WCAG AA contrast in either theme.

## Palette ("calm ink")

The greys are tinted slightly toward ink blue (the Hermes Agent site was a mood reference, not something to copy). There is one warm accent, a toned version of Iconger orange. Periwinkle appears only for experimental things.

| Token | Dark | Light |
|---|---|---|
| bg (window) | `#15151E` | `#F4F4F8` |
| surface (card/panel) | `#1D1D28` | `#FFFFFF` |
| elevated (hover/selected) | `#262633` | `#E8E8F0` |
| border | `#2E2E3D` | `#D6D6E2` |
| text | `#ECECF3` | `#15151E` |
| text2 (secondary) | `#A3A3B8` | `#4A4A5E` |
| muted | `#6E6E85` | `#6E6E85` |
| accent | `#F08A4B` | `#B4501A` |
| accentSoft | `#33261F` | `#F7E6DA` |
| onAccent | `#1A1006` | `#FFFFFF` |
| experimental | `#9C9CF7` | `#5B5BD6` |
| experimentalSoft | `#25253F` | `#E7E7FB` |
| success | `#4CC38A` | `#15803D` |
| danger | `#EF5A5A` | `#DC2626` |
| taskbar | `#1A1A24` | `#EDEDF3` |

Contrast checked: accent is 7.1:1 on the dark background and 5.1:1 on white, and text2 is above 6:1 on cards in both themes. The builder adds `warning`, `*Soft` and any other tokens the current code needs, derived the same way, and checks them for AA.

## Typography

Geist, static TTFs from the `geist` npm package (`geist@1.9.2`, `dist/fonts/geist-sans/Geist-{Regular,SemiBold,Bold}.ttf`, OFL). They are downloaded at build time and embedded as RCDATA, the same way Lucide is. That adds about 380 KB to the exe. Segoe UI stays merged in behind Geist as a glyph fallback for scripts Geist doesn't cover, and the CJK fallback stays as it is. Sizes stay where they are unless a screen needs otherwise.

Icons: Lucide, unchanged. It is already in the app and is shadcn's default set.

## Layout (all pages)

- Flat window: the sidebar and content sit straight on `bg`, separated by a 1px border. The inset content panel goes away. Cards are `surface` with a 1px border and a 12px radius.
- The sidebar keeps its three tabs. The active tab has an `elevated` fill, primary text and an accent icon. The orange bar on the window edge goes away.
- The title bar is unchanged apart from colours.

## Pinned page

- **Header:** "Pinned apps" plus one line: "This is your taskbar. Click an app to change its icon."
- **Taskbar strip:** full content width, `taskbar` fill, 12px radius. Icons are shown at real taskbar size and centred. A dimmed Start glyph comes first, as decoration only. Then come live pins in taskbar order, then running unpinned apps, the same order Windows uses.
  - Running apps get a short muted underline. The selected app gets an `elevated` slot fill and a longer accent underline whose width animates.
  - Unpinned running apps get a small `experimental` dot at the icon's top-right.
  - Hovering shows a tooltip with the app name, plus "✓ Custom icon" when it has one.
  - While editing, the selected slot shows the **candidate** icon live (as `DrawTaskbarPreview` does today), including the existing hop animation.
- **Under the bar:** on the left, "N leftover shortcuts · Clean up", shown only when N > 0. Clean up opens the existing cleanup dialog. On the right is a legend: dot + "Not pinned (experimental)", shown only when the bar has such apps.
- **Nothing selected:** a dashed empty area: "Pick an app on the taskbar" / "Nothing changes until you press Apply. You can restore the original any time."
- **Editing:** the editor opens below the bar and the bar stays put. Left column: app name, the experimental note (dot + "Not pinned · experimental" + one sentence) when relevant, Current → New preview, the Adjust chips and sliders, Apply (accent) and Restore original (text button). Right column: the icon picker as today (This app / From a file, search, Built into X, Icon libraries with style chips). Esc or clicking the selected app again closes the editor.

## Restore page

- Header plus "Restore all" (outlined in red) as today.
- A search field filters by app name: "Search N changed icons".
- One `surface` card holds every row, with dividers between rows. Each row shows the current icon → the original icon (smaller and dimmed), the name, then the subtitle: "Original: …", or for unpinned apps a dot plus the subtitle in the experimental colour. The Restore button sits at the right. Rows for apps that are no longer pinned keep "Forget".
- The empty state stays ("Nothing to restore").

## Settings page

Grouped cards with a small section label above each and 64px rows (title, optional subtitle, control on the right):

1. **Appearance:** Theme with System / Light / Dark. System is the default.
2. **Icons:** Search online icon libraries (toggle); Icon style (dropdown, same setting as the editor's style chips); Downloaded icons + size + Clear.
3. **Experimental** (label and card tinted periwinkle): Custom icons for apps that aren't pinned (toggle).
4. **Startup and updates:** Start with Windows; Show Iconger in the Start menu; Check for updates at startup; version row + Check now.
5. **Icon not updating?:** Ask before restarting Explorer; Clear the icon cache on restart.
6. **Your setup:** Back up or move your icons (Import / Export); Data folder (Open).
7. Footer links: GitHub on the left, "Quit Iconger completely" in danger red on the right.

The existing text and behaviour of each setting stay. Only the layout changes.

## Theme switching

- New setting `theme` with values `system`, `light` and `dark`, saved in settings.ini. Default is `system`.
- `system` reads `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme` and updates when Windows sends `WM_SETTINGCHANGE` with "ImmersiveColorSet".
- On a switch: rebuild the ImGui style colours, update the DWM title bar (`DWMWA_USE_IMMERSIVE_DARK_MODE`, border colour) and the window background brush (today `bgColorRef`), and redraw. An instant switch is fine.

## Approaches considered

**Theming** (my call):
- **A. Runtime palette (chosen):** `theme.h` keeps the same token names, but they become fields of a `Palette` struct with a dark and a light instance. The current one is read at draw time. Call sites change mechanically (`primary` → `C().primary` or similar). It is one source of truth and lets the theme switch live.
- B. Only ImGui style colours: not enough. Most drawing uses raw `ImDrawList` colours (`theme::` constants across about 10 files plus about 19 raw `IM_COL32` in app code), so those wouldn't switch.
- C. Two builds or a restart to switch theme: simpler, but it can't follow Windows live, and that was asked for.

**Taskbar** (my call):
- **A. Grow the existing `DrawTaskbarPreview` into the page's top strip (chosen):** reuses the slot maths, the candidate preview and the hop. The editor's own small taskbar preview goes away, because the top bar now does its job.
- B. A new widget beside the old preview: two taskbars on one screen, so rejected.

## Decided with the user

- Accent: toned Iconger orange, not the reference's blue.
- Leftover shortcuts: one line under the bar with a Clean up action.
- Taskbar: close to Windows 11, at real size.
- Font: Geist. Icons: keep Lucide.
- Palette mood: calm ink greys (Hermes as reference only).

## Calls I made (check these)

- The Pinned page search field (Ctrl+F) is removed, because the taskbar is the list. F5 reload and "Open pinned folder" become small icon buttons next to the header.
- Leftover shortcuts can only be cleaned up, not edited.
- Clicking an unpinned app while the experimental feature is off keeps today's "turn it on?" dialog. Once it's on, the editor shows only the short purple note.
- Restore loads each original icon to show the before → after pair. If the original can't be loaded, it shows a muted placeholder tile.
- If the taskbar has more apps than fit, the strip scrolls sideways with a fade at the edges.
- The welcome screen, What's new and the update dialogs get the new colours but no layout changes.

## Left to the builder

- Exact sizes and spacing beyond the mockups, and the animation timings (keep the existing `anim::` helpers).
- How `C()` or the palette accessor is named, and whether colours are cached per frame.
- The order of commits. Suggested: palette refactor keeping today's colours (no visual change) → swap in calm ink dark → light theme + setting → Geist → Pinned page → Restore → Settings → screenshots and README.
- Updating `site/img/shots/*` and the README screenshot after the redesign ships (the release routine).
