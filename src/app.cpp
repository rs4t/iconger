// Lifecycle, data and actions (apply, restore, Explorer restart).
#include "app_internal.h"
#include <dwmapi.h>

using namespace appui;
using Microsoft::WRL::ComPtr;

// ============================================================================
// Lifecycle / data
// ============================================================================

void App::Init(HWND hwnd, float dpiScale)
{
    m_hwnd = hwnd;
    m_startedAt = ImGui::GetTime();
    m_settings.Load();
    m_backup.Load();
    m_winRules.Load();
    CleanupAfterUpdate(ExePath());
    ApplyStyle(dpiScale);
    ApplyTheme();
    Reload();

    // "What's new": once per new version, with the notes built into this exe
    if (HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(1002), RT_RCDATA)) {
        if (HGLOBAL mem = LoadResource(nullptr, res))
            m_notes.assign((const char*)LockResource(mem), SizeofResource(nullptr, res));
    }
    if (m_notes.find_first_not_of(" \t\r\n") == std::string::npos) m_notes.clear();
    const std::wstring version = Utf8ToWide(ICONGER_VERSION);
    if (m_settings.welcomed && m_settings.lastSeenVersion != version) {
        m_showWhatsNew = !m_notes.empty();
        if (!m_showWhatsNew) { m_settings.lastSeenVersion = version; m_settings.Save(); }
    }

    // on the very first run these wait for the welcome screen's choices
    if (m_settings.welcomed) {
        if (m_settings.startMenuShortcut) EnsureStartMenuShortcut(ExePath());
        if (m_settings.checkUpdates) StartUpdateCheck(false);
    }

    // EXPERIMENTAL: icons for running apps that aren't pinned
    m_startsWithWindows = StartsWithWindows();
    UpdateKeeper();
    // keep the login entry pointing at this exe (it may have been moved)
    if (KeepsRunningInBackground() && m_startsWithWindows) SetStartWithWindows(true, ExePath());
    RemoveOldStartButtonPicture(); // 0.13.0 showed a picture; now the icon is recoloured
    UpdateAccentTint();
    if (HasStartButtonColor() || HasAccentTint()) m_startHelper = EnsureStartButtonHelper(m_startHelperError);
    // re-applies icons apps put back, and refreshes the "Running now" list
    SetTimer(m_hwnd, kKeeperTimerId, 2000, nullptr);
}

void App::CleanupUnusedIcons()
{
    // Every icon applied (or just previewed from a file) leaves an .ico behind. Recycle the
    // ones nothing points at any more. Only if every shortcut could be read: a profile that's
    // half loaded must never look like "nothing uses these".
    std::vector<std::wstring> used;
    for (const std::wstring& folder : { GetPinnedShortcutsFolder(), AppShortcutsFolder(false) }) {
        WIN32_FIND_DATAW ffd = {};
        HANDLE h = FindFirstFileW((folder + L"\\*.lnk").c_str(), &ffd);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) return;
            continue;
        }
        bool readAll = true;
        do {
            PinnedShortcut sc;
            if (ReadShortcut(folder + L"\\" + ffd.cFileName, sc)) used.push_back(sc.iconPath);
            else readAll = false;
        } while (readAll && FindNextFileW(h, &ffd));
        FindClose(h);
        if (!readAll) return;
    }
    for (const auto& kv : m_backup.Entries()) used.push_back(kv.second.iconPath);
    for (const auto& kv : m_winRules.All()) used.push_back(kv.second);
    used.push_back(m_cand.path);

    std::wstring from;
    for (const std::wstring& f : UnusedIconFiles(IconsDir(), used)) { from += f; from.push_back(L'\0'); }
    if (from.empty()) return;
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op = {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NO_UI; // Recycle Bin: a shortcut elsewhere may still use one
    SHFileOperationW(&op);
}

void App::ReleaseGraphics()
{
    // everything that holds a GPU texture; the pictures behind them (candidate, adjustments,
    // which app is open) stay, so RestoreGraphics can make them again
    for (auto& e : m_entries) e.icon.Reset();
    m_editingPreview.Reset();
    m_cand.preview.Reset();
    m_cand.taskbar.Reset();
    m_grid.textures.clear();
    m_grid.loaded = 0;
    m_origIcons.clear();
    m_library.Reset(); // the index of ~40,000 icons too; it's cached on disk
}

void App::RestoreGraphics(float dpiScale)
{
    ApplyTheme();           // it may have changed meanwhile
    SetDpiScale(dpiScale);  // makes every texture again, at the current scale
    if (m_editing >= 0 && m_settings.onlineLibraries && !m_entries[m_editing].sc.startButton) {
        m_library.EnsureIndex();
        SearchLibraries();
    }
}

bool App::OnKeeperTimer(bool refreshList)
{
    m_keeper.Tick();
    // EXPERIMENTAL: Explorer forgets the Start button helper when it restarts
    if (HasStartButtonColor() || HasAccentTint()) {
        StartHelper before = m_startHelper;
        m_startHelper = EnsureStartButtonHelper(m_startHelperError);
        // the accent colour changed (new wallpaper, or Settings): the helper retints, the Start preview follows
        const bool accent = UpdateAccentTint() && IsWindowVisible(m_hwnd);
        if (accent) RefreshTintPreviews();
        if (accent || (m_startHelper != before && m_editing >= 0 && m_entries[m_editing].sc.startButton)) return true;
    }
    // the "Running now" list follows apps opening and closing, but only while it's on screen
    // (OnShown reloads everything when the window comes back)
    if (!refreshList || !IsWindowVisible(m_hwnd) || IsIconic(m_hwnd) || !m_settings.welcomed || m_showWhatsNew ||
        m_page != Page::Pinned || m_editing >= 0)
        return false;
    return RefreshRunningApps();
}

void App::OnShown()
{
    Reload();
    m_startedAt = ImGui::GetTime();
    // the UI hasn't seen the mouse since the window was hidden; without this, a click
    // before the mouse moves (e.g. on the close button it's resting on) would be missed
    POINT pt;
    if (GetCursorPos(&pt) && ScreenToClient(m_hwnd, &pt))
        ImGui::GetIO().AddMousePosEvent((float)pt.x, (float)pt.y);
}

void App::SetUnpinnedIcons(bool enable)
{
    m_settings.unpinnedIcons = enable;
    m_settings.Save();
    UpdateKeeper();
    // starts with Windows by default, so icons are back after a restart
    if (enable) m_startsWithWindows = SetStartWithWindows(true, ExePath());
    else UpdateStartWithWindows();
    for (auto& e : m_entries)
        if (e.sc.running) ReloadEntry(e);
}

// EXPERIMENTAL: pinned apps' windows get the pin's custom icon too. Ungrouped taskbar buttons
// ("never combine", or taskbar mods) show the window's icon, not the pin's (issue #3).
void App::SetWindowIcons(bool enable)
{
    m_settings.windowIcons = enable;
    m_settings.Save();
    UpdateKeeper();
    if (enable) m_startsWithWindows = SetStartWithWindows(true, ExePath());
    else UpdateStartWithWindows();
}

void App::UpdateKeeper()
{
    if (!m_settings.unpinnedIcons && !m_settings.windowIcons) {
        m_keeper.Stop(); // every changed window gets its own icon back
        return;
    }
    if (!m_settings.unpinnedIcons) // windows changed for apps that aren't pinned go back
        for (const auto& kv : m_winRules.All()) m_keeper.RestoreApp(kv.first);
    SyncPinnedWindowIcons();
    m_keeper.Start(m_settings.unpinnedIcons ? &m_winRules : nullptr);
}

void App::SyncPinnedWindowIcons()
{
    std::vector<std::wstring> ids;
    for (const auto& e : m_entries)
        if (!e.sc.appId.empty()) ids.push_back(e.sc.appId);
    m_keeper.SetPinnedAppIds(ids);
    std::map<std::wstring, std::wstring> icons;
    for (const auto& e : m_entries) {
        if (!m_settings.windowIcons) break;
        const PinnedShortcut& sc = e.sc;
        if (sc.running || sc.packaged || sc.startButton || !sc.onTaskbar || !IsCustomized(e)) continue;
        const std::wstring ico = ExpandEnv(sc.iconPath);
        // shortcut: matched by the pin's target, so launcher pins (Update.exe --processStart ...)
        // don't reach the app's own process; match by AppUserModelID if those come up
        if (LowerExt(sc.targetPath) == L".exe" && LowerExt(ico) == L".ico")
            icons[WindowIconRules::Key(sc.targetPath)] = ico;
    }
    m_keeper.SetPinnedIcons(std::move(icons));
}

// EXPERIMENTAL: app icons and the Start button follow Windows' accent colour (via the helper in Explorer).
void App::SetAccentTint(bool enable)
{
    if (!::SetAccentTint(enable)) {
        ui::Toast(ui::ToastKind::Error, "Couldn't read Windows' accent colour.");
        return;
    }
    if (enable) m_startHelper = EnsureStartButtonHelper(m_startHelperError);
    UpdateStartWithWindows(); // the helper has to be loaded again after each sign-in
    RefreshTintPreviews();
    if (!enable) return;
    if (m_startHelper == StartHelper::Busy)
        ui::Toast(ui::ToastKind::Warning, "Another program is already customizing the taskbar, so the tint can't show while it runs.");
    else if (m_startHelper == StartHelper::NeedsRestart)
        ui::Toast(ui::ToastKind::Warning, "Restart Explorer once to see the tint (Iconger was updated).");
    else if (m_startHelper == StartHelper::Failed)
        ui::Toast(ui::ToastKind::Error, "The taskbar couldn't change: " + m_startHelperError + ".");
}

// Running apps with a taskbar button that aren't pinned (listed even while the
// experimental feature is off, so clicking one can offer to turn it on).
// Grouped under a pin on the taskbar. The app ID catches pins whose target isn't the running
// exe: launchers (Discord's Update.exe), a shortcut to another copy of the app (issue #5).
bool App::IsPinned(const RunningApp& app) const
{
    return std::any_of(m_entries.begin(), m_entries.end(), [&](const Entry& e) {
        return !e.sc.running && e.sc.onTaskbar &&
               (_wcsicmp(e.sc.targetPath.c_str(), app.exe.c_str()) == 0 ||
                (!app.appId.empty() && _wcsicmp(e.sc.appId.c_str(), app.appId.c_str()) == 0)); });
}

void App::AddRunningApps()
{
    for (const RunningApp& app : EnumerateTaskbarApps()) {
        if (IsPinned(app)) continue;
        Entry e;
        e.sc.running = true;
        e.sc.displayName = app.name;
        e.sc.targetPath = app.exe;
        if (const std::wstring* ico = m_winRules.Get(app.exe)) e.sc.iconPath = *ico;
        e.icon = LoadEntryIcon(e.sc, S(40));
        m_entries.push_back(std::move(e));
    }
}

bool App::RefreshRunningApps()
{
    if (m_editing >= 0) return false; // indexes must stay put while an app is open
    std::vector<std::wstring> now, shown;
    for (const RunningApp& app : EnumerateTaskbarApps())
        if (!IsPinned(app)) now.push_back(WindowIconRules::Key(app.exe)); // pinned ones are listed as pins
    for (const auto& e : m_entries)
        if (e.sc.running) shown.push_back(WindowIconRules::Key(e.sc.targetPath));
    std::sort(now.begin(), now.end());
    std::sort(shown.begin(), shown.end());
    if (now == shown) return false;
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [](const Entry& e) { return e.sc.running; }),
                    m_entries.end());
    AddRunningApps();
    return true;
}

void App::Shutdown()
{
    KillTimer(m_hwnd, kKeeperTimerId);
    m_keeper.Stop(); // windows get their own icons back before ours are destroyed
    if (m_restartThread.joinable()) m_restartThread.join();
    m_entries.clear();
    m_editingPreview.Reset();
    m_cand = Candidate();
    m_adjust = IconAdjust();
    m_grid.Clear();
    m_library.Clear();
}

void App::ApplyTheme()
{
    theme::SetDark(theme::ResolveDark(m_settings.theme));
    ApplyStyle(Scale());
    // The window draws its own title bar (WM_NCCALCSIZE in main.cpp). Match what Windows
    // still draws (borders, system menu) and, on Windows 11, the 1 px border colour.
    BOOL dark = theme::IsDark();
    DwmSetWindowAttribute(m_hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    COLORREF borderCol = theme::BorderColorRef();
    DwmSetWindowAttribute(m_hwnd, 34 /*DWMWA_BORDER_COLOR*/, &borderCol, sizeof(borderCol));
    HBRUSH old = (HBRUSH)SetClassLongPtrW(m_hwnd, GCLP_HBRBACKGROUND, (LONG_PTR)CreateSolidBrush(theme::BgColorRef()));
    if (old) DeleteObject(old);
    ui::KeepAnimating(0.1f);
}

void App::SetDpiScale(float scale)
{
    ApplyStyle(scale);
    // textures were extracted at pixel size for the old scale
    for (auto& e : m_entries) e.icon = LoadEntryIcon(e.sc, S(40));
    if (m_editing >= 0) m_editingPreview = LoadEntryIcon(m_entries[m_editing].sc, S(96));
    if (m_cand) { // re-render at the new pixel sizes, keeping the adjustments
        m_cand.base96 = CandidateImage((int)std::lround(S(96)));
        m_cand.base24 = CandidateImage((int)std::lround(S(24)));
        RefreshCandidatePreview();
    }
    if (!m_grid.path.empty()) m_grid.Open(m_grid.path);
    m_origIcons.clear();
    // library thumbnails re-render on their own: LibrarySearch::Pump sees the new size
}

Texture App::LoadEntryIcon(const PinnedShortcut& sc, float px) const
{
    int size = std::max(16, (int)std::lround(px));
    if (sc.startButton) return Texture(StartButtonPreview(size));
    std::wstring path;
    int index = 0;
    ResolveShortcutIcon(sc, path, index);
    Image img;
    // Our own extraction first: the shell's icon cache would show the old icon
    // until Explorer restarts. Fall back to the shell for Store apps etc.
    if (!LoadIconImage(path, index, size, img))
        LoadShellItemImage(ShellPath(sc), size, img);
    ColorMatrix tint{}; // EXPERIMENTAL: as the taskbar shows it, with the accent tint
    if (AccentTintFor(EntryAppId(sc), tint)) ApplyColorMatrix(img, tint);
    return Texture(img);
}

std::wstring App::EntryAppId(const PinnedShortcut& sc) const
{
    return TaskbarAppId(sc.startButton, sc.aumid, sc.displayName);
}

void App::RefreshTintPreviews()
{
    if (!IsWindowVisible(m_hwnd)) return; // no graphics while hidden; OnShown reloads them
    for (auto& e : m_entries) e.icon = LoadEntryIcon(e.sc, S(40));
    if (m_editing >= 0) m_editingPreview = LoadEntryIcon(m_entries[m_editing].sc, S(96));
}

void App::Reload()
{
    std::wstring keepLnk = m_editing >= 0 ? EntryKey(m_entries[m_editing].sc) : L"";
    m_entries.clear();
    if (StartButtonSupported()) { // EXPERIMENTAL: the Start button, first on the taskbar
        Entry e;
        e.sc.startButton = true;
        e.sc.displayName = L"Start";
        e.icon = LoadEntryIcon(e.sc, S(40));
        m_entries.push_back(std::move(e));
    }
    bool backupChanged = false, healed = false;
    for (auto& sc : EnumeratePinnedShortcuts()) {
        // A pin made from one of our packaged-app shortcuts started out as the app's own
        // icon. Remember that, so Restore can give it back like for any other pin.
        // (Only while it has a custom icon: once restored, it has none.)
        if (!sc.iconPath.empty() && !IsOwnIconFile(sc.iconPath) && !m_backup.Has(sc.lnkPath) && !IcongerAppShortcut(sc).empty()) {
            m_backup.RecordIfMissing(sc.lnkPath, IconBackupEntry{ L"", 0 });
            backupChanged = true;
        }
        // A Store app pin left with no icon file (restored by an older version) shows a
        // blank page on the taskbar: give it the app's own icon as a file.
        if (sc.onTaskbar && sc.iconPath.empty() && NeedsOwnIconFile(sc)) {
            std::wstring own = WriteOwnIconFile(sc.aumid);
            if (!own.empty() && SetShortcutIcon(sc.lnkPath, own, 0)) { sc.iconPath = own; healed = true; }
        }
        if (sc.onTaskbar) sc.appId = sc.packaged ? sc.aumid : TaskbarAppIdForShortcut(sc.lnkPath);
        Entry e;
        e.sc = std::move(sc);
        e.icon = LoadEntryIcon(e.sc, S(40));
        m_entries.push_back(std::move(e));
    }
    if (backupChanged) m_backup.Save();
    if (healed) SignalIconChange();
    AddRunningApps();
    SyncPinnedWindowIcons();
    m_editing = -1;
    if (!keepLnk.empty()) {
        for (int i = 0; i < (int)m_entries.size(); ++i)
            if (_wcsicmp(EntryKey(m_entries[i].sc).c_str(), keepLnk.c_str()) == 0) m_editing = i;
        if (m_editing < 0) CloseEditor(); // it was unpinned meanwhile
    }
}

void App::ReloadEntry(Entry& e)
{
    PinnedShortcut fresh;
    if (e.sc.startButton) {
        // nothing to read: the colours are in their own file
    } else if (e.sc.running) {
        const std::wstring* ico = m_winRules.Get(e.sc.targetPath);
        e.sc.iconPath = ico ? *ico : L"";
    } else if (!e.sc.packaged && ReadShortcut(e.sc.lnkPath, fresh)) {
        e.sc = std::move(fresh);
    }
    e.icon = LoadEntryIcon(e.sc, S(40));
    if (m_editing >= 0 && &m_entries[m_editing] == &e) m_editingPreview = LoadEntryIcon(e.sc, S(96));
    if (!e.sc.running && !e.sc.startButton) SyncPinnedWindowIcons();
}

bool App::IsCustomized(const Entry& e) const
{
    if (e.sc.startButton) return HasStartButtonColor();
    if (e.sc.running) return m_winRules.Get(e.sc.targetPath) != nullptr;
    return !e.sc.packaged && m_backup.Has(e.sc.lnkPath);
}

bool App::IsBusy() const
{
    return m_restarting || m_grid.loaded < m_grid.count || ui::IsAnimating() || m_jobs.Busy();
}

// ============================================================================
// Actions
// ============================================================================

void App::OpenEditor(int index)
{
    m_editing = index;
    m_editorAt = ImGui::GetTime();
    m_editingPreview = LoadEntryIcon(m_entries[index].sc, S(96));
    m_cand = Candidate();
    m_adjust = IconAdjust();
    m_fileLib.clear();
    m_grid.Clear();
    const auto& sc = m_entries[index].sc;
    // "This app" has the app's own icons plus library matches; without either, start on files
    bool ownIcons = !sc.targetPath.empty() && CountIcons(sc.targetPath) > 1;
    m_tab = ownIcons || m_settings.onlineLibraries ? SourceTab::ThisApp : SourceTab::File;
    // File Explorer: the libraries call it "file" (or "folder"), and its name changes with the Windows language
    const bool explorer = _wcsicmp(sc.aumid.c_str(), L"Microsoft.Windows.Explorer") == 0 ||
                          _wcsicmp(FileStem(sc.targetPath).c_str(), L"explorer") == 0;
    strncpy_s(m_libQuery, explorer ? "file" : WideToUtf8(sc.displayName).c_str(), _TRUNCATE);
    m_libEditTime = -1;
    m_libBrowse = kBrowsePage;
    m_library.Clear();
    if (sc.startButton) {
        // EXPERIMENTAL: only its colours change. Start from the logo with the saved colours.
        SetCandidatePixels(StockStartLogo(256), "start", "Windows logo");
        LoadStartButtonColor(m_adjust);
        RefreshCandidatePreview();
        return;
    }
    if (m_settings.onlineLibraries) m_library.EnsureIndex();
    SearchLibraries();
}

void App::CloseEditor()
{
    m_editing = -1;
    m_editingPreview.Reset();
    m_cand = Candidate();
    m_adjust = IconAdjust();
    m_grid.Clear();
    m_library.Clear();
}

void App::SetCandidate(const std::wstring& path, int index, const std::string& label)
{
    Candidate c;
    c.path = path;
    c.index = index;
    c.label = label;
    c.id = WideToUtf8(FileStem(path)) + "-" + std::to_string(index);
    if (!LoadIconImage(path, index, (int)std::lround(S(96)), c.base96) ||
        !LoadIconImage(path, index, (int)std::lround(S(24)), c.base24)) {
        ui::Toast(ui::ToastKind::Error, "Couldn't read an icon from that file.");
        return;
    }
    if (!m_cand) m_adjustAt = ImGui::GetTime();
    m_candAt = ImGui::GetTime();
    m_cand = std::move(c);
    m_adjust = IconAdjust();
    RefreshCandidatePreview();
}

void App::SetCandidatePixels(Image master, const std::string& id, const std::string& label)
{
    if (master.empty()) return;
    Candidate c;
    c.master = std::move(master);
    c.id = id;
    c.label = label;
    c.base96 = MakeSquareResized(c.master, (int)std::lround(S(96)));
    c.base24 = MakeSquareResized(c.master, (int)std::lround(S(24)));
    if (!m_cand) m_adjustAt = ImGui::GetTime();
    m_candAt = ImGui::GetTime();
    m_cand = std::move(c);
    m_adjust = IconAdjust();
    RefreshCandidatePreview();
}

Image App::CandidateImage(int size) const
{
    Image img;
    if (!m_cand.path.empty()) LoadIconImage(m_cand.path, m_cand.index, size, img);
    else if (!m_cand.master.empty()) img = MakeSquareResized(m_cand.master, size);
    return img;
}

void App::RedrawBrandTile()
{
    if (m_cand.brandSvg.empty()) return;
    m_cand.master = MakeBrandTile(m_cand.brandSvg, m_cand.tileColor, 256, m_cand.tileShape);
    m_cand.base96 = MakeSquareResized(m_cand.master, (int)std::lround(S(96)));
    m_cand.base24 = MakeSquareResized(m_cand.master, (int)std::lround(S(24)));
    RefreshCandidatePreview();
}

void App::RefreshCandidatePreview()
{
    Image large = m_cand.base96, tiny = m_cand.base24;
    if (m_editing >= 0 && m_entries[m_editing].sc.startButton) {
        // the same colour matrix the Start button gets, so the preview shows what it will look like
        const ColorMatrix m = AdjustColorMatrix(m_adjust);
        ApplyColorMatrix(large, m);
        ApplyColorMatrix(tiny, m);
    } else {
        ApplyAdjust(large, m_adjust);
        ApplyAdjust(tiny, m_adjust);
    }
    m_cand.preview = Texture(large);
    m_cand.taskbar = Texture(tiny);
}

void App::CustomizeCurrentIcon()
{
    if (m_editing < 0) return;
    const PinnedShortcut& sc = m_entries[m_editing].sc;
    std::wstring path;
    int index = 0;
    ResolveShortcutIcon(sc, path, index);
    Image probe;
    if (!path.empty() && LoadIconImage(path, index, 32, probe)) {
        SetCandidate(path, index, "Current icon");
        return;
    }
    // Store apps / shell items: no icon file, so work from the shell's rendering
    Image shell;
    if (LoadShellItemImage(ShellPath(sc), 256, shell))
        SetCandidatePixels(std::move(shell), WideToUtf8(sc.displayName) + "-current", "Current icon");
    else
        ui::Toast(ui::ToastKind::Error, "Couldn't read the current icon.");
}

void App::HandlePickedFile(const std::wstring& path)
{
    if (m_editing >= 0 && m_entries[m_editing].sc.startButton) {
        ui::Toast(ui::ToastKind::Info, "The Start button keeps its own icon: you can change its colours.");
        return;
    }
    std::string name = U8(FileStem(path) + LowerExt(path));
    switch (ClassifyIconSource(path)) {
    case IconSourceKind::IconLibrary:
        if (CountIcons(path) <= 0) {
            ui::Toast(ui::ToastKind::Warning, name + " doesn't contain any icons.");
            return;
        }
        m_tab = SourceTab::File;
        m_fileLib = path;
        break;
    case IconSourceKind::IcoFile:
    case IconSourceKind::ImageFile: {
        std::string err;
        std::wstring ico = ImportIconFile(path, err);
        if (ico.empty()) { ui::Toast(ui::ToastKind::Error, name + ": " + err); return; }
        SetCandidate(ico, 0, name);
        break;
    }
    default:
        ui::Toast(ui::ToastKind::Error, "Unsupported file: " + name + ". Use .png, .jpg, .ico, .exe or .dll.");
    }
}

void App::ApplyCommandLine(int argc, wchar_t** argv)
{
    // Collect first, then act in dependency order (--icon needs the editor from --open,
    // --adjust needs the icon), so the options work in any order.
    std::wstring page, open, icon, adjust, tour;
    for (int i = 1; i + 1 < argc; i += 2) {
        std::wstring arg = argv[i], val = argv[i + 1];
        if (arg == L"--page") page = val;
        else if (arg == L"--open") open = val;
        else if (arg == L"--icon") icon = val;
        else if (arg == L"--adjust") adjust = val;
        else if (arg == L"--tour") tour = val;
        else --i; // unknown flag: its "value" may be the next flag
    }

    if (!page.empty())
        m_page = page == L"restore" ? Page::Restore : page == L"settings" ? Page::Settings : Page::Pinned;
    if (!open.empty()) {
        // prefer the live pin over a leftover copy with the same name
        for (int pass = 0; pass < 2 && m_editing < 0; ++pass)
            for (int j = 0; j < (int)m_entries.size(); ++j)
                if (m_entries[j].sc.onTaskbar == (pass == 0) &&
                    _wcsicmp(m_entries[j].sc.displayName.c_str(), open.c_str()) == 0) { OpenEditor(j); break; }
    }
    if (!icon.empty() && m_editing >= 0) {
        if (icon == L"current") {
            CustomizeCurrentIcon(); // same as the "Customize current icon" button
        } else {
            // "file" or "file.exe,index": preview it, nothing is applied
            size_t comma = icon.rfind(L',');
            bool hasIndex = comma != std::wstring::npos && comma + 1 < icon.size() &&
                            icon.find_first_not_of(L"0123456789", comma + 1) == std::wstring::npos;
            std::wstring file = ExpandEnv(hasIndex ? icon.substr(0, comma) : icon);
            if (hasIndex && ClassifyIconSource(file) == IconSourceKind::IconLibrary) {
                int index = _wtoi(icon.c_str() + comma + 1);
                bool own = _wcsicmp(file.c_str(), m_entries[m_editing].sc.targetPath.c_str()) == 0;
                m_tab = own ? SourceTab::ThisApp : SourceTab::File;
                if (!own) m_fileLib = file;
                SetCandidate(file, index, U8(FileStem(file)) + " #" + std::to_string(index));
            } else {
                HandlePickedFile(file);
            }
        }
    }
    if (!adjust.empty() && m_cand) {
        // "hue=40,saturation=140,brightness=-10,contrast=110,tint=50"
        std::string spec = WideToUtf8(adjust);
        for (size_t pos = 0; pos < spec.size();) {
            size_t end = spec.find_first_of(", ", pos);
            if (end == std::string::npos) end = spec.size();
            std::string kv = spec.substr(pos, end - pos);
            size_t eq = kv.find('=');
            if (eq != std::string::npos) {
                std::string k = kv.substr(0, eq);
                float v = (float)atof(kv.c_str() + eq + 1);
                if (k == "hue") m_adjust.hue = std::clamp(v, -180.0f, 180.0f);
                else if (k == "saturation") m_adjust.saturation = std::clamp(v, 0.0f, 200.0f);
                else if (k == "brightness") m_adjust.brightness = std::clamp(v, -100.0f, 100.0f);
                else if (k == "contrast") m_adjust.contrast = std::clamp(v, 0.0f, 200.0f);
                else if (k == "tint") m_adjust.tintAmount = std::clamp(v, 0.0f, 100.0f);
            }
            pos = end + 1;
        }
        RefreshCandidatePreview();
    }
    if (!tour.empty()) SetTourStep(std::clamp(_wtoi(tour.c_str()) - 1, 0, 5)); // --tour 1..6: start the tour at that step
}

void App::OnFilesDropped(const std::vector<std::wstring>& files)
{
    if (files.empty()) return;
    if (m_page != Page::Pinned || m_editing < 0) {
        ui::Toast(ui::ToastKind::Info, "Open an app first, then drop the icon on it.");
        return;
    }
    HandlePickedFile(files.front());
}

void App::BrowseForIcon()
{
    if (m_editing >= 0 && m_entries[m_editing].sc.startButton) return; // colours only
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    const COMDLG_FILTERSPEC filters[] = {
        { L"All supported", L"*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tga;*.exe;*.dll;*.icl;*.cpl;*.mun" },
        { L"Images", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tga" },
        { L"Icons", L"*.ico" },
        { L"Programs and libraries", L"*.exe;*.dll;*.icl;*.cpl;*.mun" },
    };
    dlg->SetFileTypes((UINT)std::size(filters), filters);
    dlg->SetTitle(L"Choose an icon");
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR);
    if (FAILED(dlg->Show(m_hwnd))) return;
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (SUCCEEDED(dlg->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        HandlePickedFile(path);
        CoTaskMemFree(path);
    }
}

void App::ApplyCandidate()
{
    if (m_editing < 0 || !m_cand) return;
    Entry& e = m_entries[m_editing];
    if (e.sc.startButton) { // EXPERIMENTAL: only colours, applied by the helper in Explorer
        ApplyStartButton();
        return;
    }
    // Every icon becomes a multi-size .ico of its own in the Iconger icons folder, so it
    // keeps working when the source is deleted or an update moves or renumbers the
    // icons of an .exe/.dll. Files that are already there (imports) are used as they are.
    std::wstring iconPath = m_cand.path;
    int iconIndex = m_cand.index;
    std::wstring iconsDir = IconsDir() + L"\\";
    bool stable = !m_cand.path.empty() && m_adjust.IsIdentity() &&
                  _wcsnicmp(m_cand.path.c_str(), iconsDir.c_str(), iconsDir.size()) == 0;
    if (!stable) {
        std::vector<Image> sizes;
        for (int sz : { 256, 128, 64, 48, 32, 24, 16 }) {
            Image img = CandidateImage(sz);
            if (img.empty()) break;
            ApplyAdjust(img, m_adjust);
            sizes.push_back(std::move(img));
        }
        std::string key = m_cand.id + "|" + WideToUtf8(m_cand.path) + "|" + std::to_string(m_cand.index) + "|" + m_adjust.Key();
        if (!m_cand.brandSvg.empty()) // a different background is a different icon file
            key += "|tile" + std::to_string((int)m_cand.tileShape) + "-" + std::to_string(m_cand.tileColor);
        uint64_t h = 1469598103934665603ull;
        for (unsigned char c : key) { h ^= c; h *= 1099511628211ull; }
        std::wstring name = Utf8ToWide(m_cand.id);
        for (auto& c : name)
            if (wcschr(L"<>:\"/\\|?*#", c) || c < 32) c = L'_';
        wchar_t hash[20];
        swprintf_s(hash, L"%08llx", (unsigned long long)(h & 0xffffffffull));
        iconPath = IconsDir() + L"\\" + name.substr(0, 40) + L"-" + hash + L".ico";
        iconIndex = 0;
        if (sizes.size() != 7 || !WriteIco(iconPath, sizes)) {
            ui::Toast(ui::ToastKind::Error, "Couldn't create the icon file.");
            return;
        }
    }

    if (e.sc.packaged) {
        ApplyToPackagedApp(iconPath, iconIndex);
        return;
    }
    if (e.sc.running) {
        // EXPERIMENTAL: a rule for this program; its windows get the icon while Iconger runs
        m_winRules.Set(e.sc.targetPath, iconPath);
        if (!m_winRules.Save()) ui::Toast(ui::ToastKind::Warning, "Icon applied, but it couldn't be saved for next time.");
        m_keeper.ApplyAll();
        ReloadEntry(e);
        m_cand = Candidate();
        m_adjust = IconAdjust();
        m_appliedAt = ImGui::GetTime();
        m_appliedKey = EntryKey(e.sc);
        const auto& blocked = m_keeper.Blocked();
        if (std::find(blocked.begin(), blocked.end(), WindowIconRules::Key(e.sc.targetPath)) != blocked.end())
            ui::Toast(ui::ToastKind::Warning, U8(e.sc.displayName) + " runs as administrator, so Windows won't let Iconger "
                                              "change its icon.");
        else
            ui::Toast(ui::ToastKind::Success, "New icon applied to " + U8(e.sc.displayName) + ". It comes back each time you open it.");
        return;
    }

    if (!SetPinnedIcon(e, iconPath, iconIndex)) {
        ui::Toast(ui::ToastKind::Error, "Couldn't save " + U8(e.sc.displayName) + ". Is the shortcut read-only?");
        return;
    }
    m_cand = Candidate();
    m_adjust = IconAdjust();
    m_appliedAt = ImGui::GetTime();
    m_appliedKey = EntryKey(e.sc);
    // SetShortcutIcon + this notification are enough for the taskbar to redraw;
    // restarting Explorer is only a manual fallback (Settings).
    SignalIconChange();
    ui::Toast(ui::ToastKind::Success, "New icon applied to " + U8(e.sc.displayName) + ".");
}

// Point a pin at an icon, backing up the original first (the first time only).
bool App::SetPinnedIcon(Entry& e, const std::wstring& iconPath, int iconIndex)
{
    IconBackupEntry original{ e.sc.iconPath, e.sc.iconIndex };
    if (!SetShortcutIcon(e.sc.lnkPath, iconPath, iconIndex)) return false;
    m_backup.RecordIfMissing(e.sc.lnkPath, original);
    if (!m_backup.Save())
        ui::Toast(ui::ToastKind::Warning, "Icon applied, but the backup file couldn't be written.");
    ReloadEntry(e);
    return true;
}

void App::ApplyToPackagedApp(const std::wstring& iconPath, int iconIndex)
{
    // A packaged app's icon lives inside its signed package and can't be changed.
    // Instead: a shortcut that launches the app (same AppUserModelID, so its window
    // groups with the pin) with our icon, which the user pins in place of the original.
    // Windows 11 has no API to pin for them, hence the guide.
    const PinnedShortcut& sc = m_entries[m_editing].sc;
    std::wstring lnk = AppShortcutsFolder() + L"\\" + SafeFileName(sc.displayName) + L".lnk";
    if (!CreateAppShortcut(lnk, sc.aumid, iconPath, iconIndex)) {
        ui::Toast(ui::ToastKind::Error, "Couldn't create the shortcut for " + U8(sc.displayName) + ".");
        return;
    }
    m_cand = Candidate();
    m_adjust = IconAdjust();
    m_pinGuideLnk = lnk;
    m_pinGuideName = U8(sc.displayName);
    m_openPinGuide = true;
}

void App::RestoreOriginal(const std::wstring& lnkPath, bool quiet)
{
    const IconBackupEntry* b = m_backup.Get(lnkPath);
    // No backup = changed before backups existed; clearing the override is the best guess.
    std::wstring path = b ? b->iconPath : L"";
    int index = b ? b->iconIndex : 0;
    std::string name = U8(FileStem(lnkPath));
    for (const auto& e : m_entries) // "Firefox", not "Firefox (2)"
        if (_wcsicmp(e.sc.lnkPath.c_str(), lnkPath.c_str()) == 0) name = U8(e.sc.displayName);
    PinnedShortcut sc;
    if (path.empty() && ReadShortcut(lnkPath, sc) && NeedsOwnIconFile(sc))
        path = WriteOwnIconFile(sc.aumid); // else a blank page on the taskbar

    if (FileExists(lnkPath) && !SetShortcutIcon(lnkPath, path, index)) {
        ui::Toast(ui::ToastKind::Error, "Couldn't restore " + name + ".");
        return;
    }
    // A packaged app's pin: the Start menu shortcut it came from goes back too.
    for (const auto& e : m_entries) {
        if (_wcsicmp(e.sc.lnkPath.c_str(), lnkPath.c_str()) != 0) continue;
        std::wstring ours = IcongerAppShortcut(e.sc);
        if (!ours.empty()) SetShortcutIcon(ours, path, 0); // so pinning it again gives the app's own icon too
    }
    m_backup.Remove(lnkPath);
    m_backup.Save();
    for (auto& e : m_entries) {
        if (_wcsicmp(e.sc.lnkPath.c_str(), lnkPath.c_str()) != 0) continue;
        ReloadEntry(e);
        if (!quiet) { m_appliedAt = ImGui::GetTime(); m_appliedKey = EntryKey(e.sc); }
    }
    SignalIconChange();
    if (!quiet) ui::Toast(ui::ToastKind::Success, "Restored the original icon of " + name + ".");
}

void App::RestoreAll()
{
    std::wstring folder = GetPinnedShortcutsFolder();
    std::vector<std::wstring> keys;
    for (const auto& kv : m_backup.Entries()) keys.push_back(folder + L"\\" + kv.first);
    for (const auto& lnk : keys) RestoreOriginal(lnk, true);
    std::vector<std::wstring> programs;
    for (const auto& kv : m_winRules.All()) programs.push_back(kv.first);
    for (const auto& exe : programs) RestoreRunningApp(exe);
    const bool start = HasStartButtonColor();
    if (start) RestoreStartButton();
    ui::Toast(ui::ToastKind::Success, "Restored " + std::to_string(keys.size() + programs.size() + start) + " icon(s).");
}

void App::RestoreRunningApp(const std::wstring& exe)
{
    m_winRules.Remove(exe);
    m_winRules.Save();
    m_keeper.RestoreApp(exe);
    for (auto& e : m_entries) {
        if (!e.sc.running || _wcsicmp(e.sc.targetPath.c_str(), exe.c_str()) != 0) continue;
        ReloadEntry(e);
        m_appliedAt = ImGui::GetTime();
        m_appliedKey = EntryKey(e.sc);
    }
}

// EXPERIMENTAL: the Start button gets the colours of the sliders (via the helper in Explorer).
void App::ApplyStartButton()
{
    std::string err;
    if (m_adjust.IsIdentity()) { // Windows' own colours: nothing to keep running for
        RestoreStartButton();
        ui::Toast(ui::ToastKind::Success, "The Start button has its own colours again.");
        return;
    }
    if (!SetStartButtonColor(m_adjust, err)) {
        ui::Toast(ui::ToastKind::Error, "Couldn't change the Start button: " + err + ".");
        return;
    }
    m_startHelper = EnsureStartButtonHelper(m_startHelperError);
    UpdateStartWithWindows(); // the helper has to be loaded again after each sign-in
    for (auto& e : m_entries)
        if (e.sc.startButton) ReloadEntry(e);
    m_appliedAt = ImGui::GetTime(); // (the sliders stay as they are: they are the colours now)
    m_appliedKey = L"start";
    if (m_startHelper == StartHelper::Busy)
        ui::Toast(ui::ToastKind::Warning, "Saved, but another program is already customizing the taskbar, so the Start "
                                          "button can't change while it runs.");
    else if (m_startHelper == StartHelper::NeedsRestart)
        ui::Toast(ui::ToastKind::Warning, "Saved. Restart Explorer once to see it (Iconger was updated).");
    else if (m_startHelper == StartHelper::Failed)
        ui::Toast(ui::ToastKind::Error, "Saved, but the Start button couldn't change: " + m_startHelperError + ".");
    else
        ui::Toast(ui::ToastKind::Success, "New Start button colours applied. Iconger keeps them while it runs in the background.");
}

void App::RestoreStartButton()
{
    ClearStartButtonColor();
    UpdateStartWithWindows();
    for (auto& e : m_entries)
        if (e.sc.startButton) ReloadEntry(e);
    if (m_editing >= 0 && m_entries[m_editing].sc.startButton) { // the sliders show Windows' colours again
        m_adjust = IconAdjust();
        RefreshCandidatePreview();
    }
    m_appliedAt = ImGui::GetTime();
    m_appliedKey = L"start";
}

// Starting with Windows is needed while anything runs in the background.
void App::UpdateStartWithWindows()
{
    const bool want = KeepsRunningInBackground();
    if (want != m_startsWithWindows) m_startsWithWindows = SetStartWithWindows(want, ExePath()) && want;
}

void App::RecycleLeftovers()
{
    // Recycle Bin, not delete: the user can always get them back.
    std::wstring from;
    int n = 0;
    for (const auto& e : m_entries)
        if (!e.sc.onTaskbar) { from += e.sc.lnkPath; from.push_back(L'\0'); ++n; }
    if (!n) return;
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op = {};
    op.hwnd = m_hwnd;
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
    if (SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted)
        ui::Toast(ui::ToastKind::Success, "Moved " + std::to_string(n) + " leftover shortcut(s) to the Recycle Bin.");
    else
        ui::Toast(ui::ToastKind::Error, "Couldn't move the leftover shortcuts.");
    Reload();
}

void App::RequestRestart()
{
    if (m_restarting) return;
    if (m_settings.confirmRestart) m_openConfirm = true;
    else StartRestart();
}

void App::StartRestart()
{
    if (m_restarting) return;
    if (m_restartThread.joinable()) m_restartThread.join();
    m_restarting = true;
    m_restartDone = false;
    bool clear = m_settings.clearIconCache;
    m_restartThread = std::thread([this, clear] {
        m_restartResult = RestartExplorer(clear);
        m_restartDone = true;
    });
}

void App::PollRestart()
{
    if (!m_restartDone) return;
    m_restartThread.join();
    m_restarting = false;
    m_restartDone = false;
    if (m_restartResult.ok) {
        ui::Toast(ui::ToastKind::Success, m_restartResult.forced
            ? "Explorer restarted (it had to be force-closed)."
            : "Explorer restarted.");
    } else {
        ui::Toast(ui::ToastKind::Error, "Explorer didn't come back. Press Ctrl+Shift+Esc, then File > Run new task > explorer.exe");
    }
}

// ============================================================================
// Icon grid
// ============================================================================

void App::IconGrid::Open(const std::wstring& file)
{
    Clear();
    path = file;
    count = std::min(CountIcons(file), 2000);
    textures.resize(std::max(count, 0));
}

bool App::IconGrid::Pump(int budget, int size)
{
    for (; loaded < count && budget > 0; ++loaded, --budget) {
        Image img;
        if (LoadIconImage(path, loaded, size, img)) textures[loaded] = Texture(img);
    }
    return loaded < count;
}
