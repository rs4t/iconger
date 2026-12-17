<div align="center">

<img src="assets/iconger-256.png" width="88" alt="Iconger logo">

# Iconger

**Pick new icons for the apps on your Windows taskbar.**

[![Download iconger.exe](https://img.shields.io/badge/Download-iconger.exe-F08A4B?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/rs4t/iconger/releases/latest/download/iconger.exe)

[![Latest version](https://img.shields.io/github/v/release/rs4t/iconger?label=version&color=F08A4B)](https://github.com/rs4t/iconger/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/rs4t/iconger/total?color=F08A4B)](https://github.com/rs4t/iconger/releases)
[![Windows 10 and 11](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4)](#is-it-safe)
[![MIT license](https://img.shields.io/github/license/rs4t/iconger?color=555)](LICENSE)

[Website](https://iconger.egorz.com/) · [All releases](https://github.com/rs4t/iconger/releases) · [Report a bug](https://github.com/rs4t/iconger/issues/new)

</div>

<br>

<p align="center">
  <img src="assets/showcase.webp" alt="The same Windows 11 taskbar (Start, File Explorer, Firefox, Obsidian, Claude, Zed) four times: with the apps' own icons, with the neon Candy pack, with Simple Icons logos on pink tiles, and with the macOS-like WhiteSur pack and a gold Start button" width="716">
</p>

## How it works

1. Download `iconger.exe` and open it. There's nothing to install and it doesn't need admin rights.
2. Iconger shows your taskbar as it is. Click an app.
3. Pick a new icon and press **Apply**. The taskbar changes right away.

<img src="assets/home.png" alt="Iconger's Pinned apps page: the taskbar's six apps in a row, with a note to pick one" width="800">

You can choose from about 40,000 free icons in twelve styles, from full-colour logos to macOS-like and line art. Iconger searches them by the app's name. You can also use one of the spare icons many apps keep inside their own `.exe` (Firefox has about 15), or your own `.png`, `.jpg` or `.ico`. Before applying, you can change the colours of any icon: hue, brightness, a tint, or your Windows accent colour.

[![Iconger's icon editor: Firefox's current icon next to a recoloured new one, colour sliders, and icons to choose from](assets/screenshot.png)](https://iconger.egorz.com/)

## Good to know

<details>
<summary><b id="is-it-safe">Is it safe? Can I undo it?</b></summary>

Iconger only changes which icon a taskbar shortcut points to. It doesn't touch the apps themselves or Windows files. It saves every original icon before the first change, and the Restore page puts back one app or all of them.

</details>

<details>
<summary><b>Store apps (Calculator, Settings, ...)</b></summary>

Windows locks their icon inside the app. Iconger makes a shortcut with your icon that opens the same app, then shows you how to swap the pin. Windows 11 doesn't let programs pin things to the taskbar themselves.

</details>

<details>
<summary><b>Apps that aren't pinned, the Start button, accent colour tint</b></summary>

Apps that are only on the taskbar while they run can get a new icon too. On Windows 11 you can also recolour the Start button and tint every taskbar icon with your accent colour. These keep Iconger running in the background (you'll see it in Task Manager, with no tray icon), and they're off until you turn them on in Settings.

</details>

<details>
<summary><b>Moving to a new PC</b></summary>

Settings > Export saves every custom icon into one `.iconger` file. Import it on the other PC.

</details>

<details>
<summary><b>An icon didn't change</b></summary>

Settings has a button that restarts Explorer and clears Windows' icon cache. Open folder windows come back by themselves. If that doesn't help, [open an issue](https://github.com/rs4t/iconger/issues/new).

</details>

## Help wanted

Iconger is made by one person so far. Contributions are welcome: new features, bug reports and fixes.

If something breaks, [open an issue](https://github.com/rs4t/iconger/issues/new) with your Iconger version (it's in Settings), your Windows version, and a screenshot or short video. A video of the taskbar fixed issue #3 in an afternoon.

To write code, pick any [open issue](https://github.com/rs4t/iconger/issues) or an idea of your own and send a pull request. For anything big, open an issue first, so we can agree on the idea before you put time into it.

Ideas go in an issue too: describe what you'd like Iconger to do.

<details>
<summary><b>Build it</b></summary>

You need Visual Studio 2022 (with the C++ workload) and CMake 3.20 or newer.

```powershell
cmake -B build
cmake --build build --config Release
.\build\Release\iconger.exe
```

Dear ImGui, stb, lunasvg, nlohmann/json and the Lucide icon font are downloaded during the first build, at pinned versions.

Run the tests with `ctest --test-dir build -C Release`. Set `ICONGER_NET_TESTS=1` to also test the online icon libraries (this downloads icons).

</details>

<details>
<summary><b>How the code is laid out</b></summary>

C++17, Win32, Direct3D 11 and Dear ImGui, in one portable `.exe`.

| Where | What |
|---|---|
| `src/shell_link.cpp` | Reads and writes taskbar shortcuts, finds pinned and Store apps |
| `src/icon_utils.cpp`, `icon_adjust.cpp` | Loads icons, writes multi-size `.ico` files, colour changes |
| `src/online_icons.cpp`, `library_search.cpp` | The twelve icon libraries: index, search, download |
| `src/window_icons.cpp` | Icons for open windows and apps that aren't pinned |
| `src/start_button*.cpp` | Start button colours and accent tint (runs inside Explorer) |
| `src/app*.cpp`, `src/ui/` | The app's pages and widgets |
| `tests/test_main.cpp` | Tests (`ctest`) |

Releases are built by GitHub Actions and published only if the tests pass. To make one, bump the version in `CMakeLists.txt`, add `.github/release-notes/vX.Y.Z.md`, and push.

</details>

<details>
<summary><b>Command line and keyboard</b></summary>

```
iconger.exe --open "Firefox"                           open the icon editor for a pinned app
iconger.exe --open "Firefox" --icon "C:\icons\fox.png" ...with that icon previewed (not applied)
iconger.exe --open "Firefox" --icon "firefox.exe,14"   ...or icon #14 of an .exe/.dll
iconger.exe --open "Firefox" --icon current            ...or the icon it has now
iconger.exe --open "Firefox" --icon "firefox.exe,10" --adjust "hue=-150,saturation=130"
iconger.exe --page restore                             start on the Restore or Settings page
iconger.exe --tour 1                                   start the guided tour (step 1 to 6)
iconger.exe --background                               start without a window (used at sign-in)
```

`F5` reload, `Ctrl+O` browse for an icon, `Ctrl+S` apply, `Esc` (or the mouse's back button) closes the editor.

Versions are `0.MINOR.PATCH` while Iconger is in beta: minor for new features, patch for fixes.

</details>

### Contributors

<a href="https://github.com/rs4t/iconger/graphs/contributors"><img src="https://contrib.rocks/image?repo=rs4t/iconger" alt="People who contributed to Iconger"></a>

### Stars over time

<a href="https://www.star-history.com/?repos=rs4t%2Ficonger&type=date&legend=top-left">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=rs4t/iconger&type=Date&theme=dark">
    <img src="https://api.star-history.com/svg?repos=rs4t/iconger&type=Date" alt="Iconger's GitHub stars over time" width="600">
  </picture>
</a>

## License

MIT. Made by [rs4t](https://github.com/rs4t).

<details>
<summary>Credits</summary>

Lucide icons are ISC licensed. The Geist font is under the SIL Open Font License 1.1.

The icon libraries are downloaded on demand, not bundled: [Dashboard Icons](https://github.com/homarr-labs/dashboard-icons) (Apache-2.0), [WhiteSur](https://github.com/vinceliuice/WhiteSur-icon-theme), [Fluent](https://github.com/vinceliuice/Fluent-icon-theme), [Papirus](https://github.com/PapirusDevelopmentTeam/papirus-icon-theme), [Tela](https://github.com/vinceliuice/Tela-icon-theme) and [Candy](https://github.com/EliverLara/candy-icons) (GPL-3.0), [Arcticons](https://github.com/Arcticons-Team/Arcticons) (CC BY-SA 4.0), [SVG Logos](https://github.com/gilbarbara/logos), [Simple Icons](https://github.com/simple-icons/simple-icons) and [CoreUI Brands](https://github.com/coreui/coreui-icons) (CC0), [Font Awesome Brands](https://github.com/FortAwesome/Font-Awesome) and [Boxicons](https://github.com/atisawd/boxicons) (CC BY 4.0). App logos are trademarks of their owners.

</details>
