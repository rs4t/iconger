#pragma once
#include <string>
#include <vector>

/// One pinned taskbar shortcut (.lnk in the User Pinned\TaskBar folder).
struct PinnedShortcut {
    std::wstring lnkPath;      // Full path to the .lnk file
    std::wstring displayName;  // File name without .lnk and without a " (2)" re-pin suffix
    std::wstring targetPath;   // What the shortcut launches (empty for shell/Store items)
    std::wstring iconPath;     // Icon location as stored in the .lnk (may contain %VARS%), empty = none
    int          iconIndex = 0;
    bool         onTaskbar = true; // false = leftover file from an earlier pin; editing it does nothing
    std::wstring aumid;        // AppUserModelID: set on shortcuts to packaged apps
    std::wstring appId;        // what the taskbar groups windows under this pin by (set by App, live pins only)
    bool         packaged = false; // pinned Store/MSIX app with no .lnk (lnkPath empty)
    bool         running = false;  // EXPERIMENTAL: running app that isn't pinned (lnkPath empty,
                                   // targetPath = the program, iconPath = its custom icon if any)
    size_t       taskbarPos = SIZE_MAX; // where the pin sits on the taskbar (sort key), SIZE_MAX = unknown
    bool         startButton = false; // EXPERIMENTAL: the Windows 11 Start button (no shortcut,
                                      // iconPath = its custom picture if any, see start_button.h)
};

/// %APPDATA%\Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar
std::wstring GetPinnedShortcutsFolder();

/// Every readable .lnk in the pinned folder: live pins first, then by name.
/// Re-pinning an app makes Windows write "App (2).lnk" and orphan "App.lnk";
/// the Taskband registry blob tells us which file the taskbar really uses.
std::vector<PinnedShortcut> EnumeratePinnedShortcuts();

/// For each .lnk file name (no folder) in the pinned folder: is it in the Taskband
/// "Favorites" blob? "Code.lnk" doesn't count as pinned just because "Visual Studio Code.lnk" is.
std::vector<bool> FilesOnTaskbar(const std::vector<unsigned char>& blob, const std::vector<std::wstring>& lnkFileNames);

/// Byte offset in the Taskband blob of each key (.lnk file name or packaged app ID), which is
/// the order the taskbar shows them in. SIZE_MAX when not found. Case-insensitive; a hit
/// that is the tail of a longer key ("Code.lnk" in "Visual Studio Code.lnk") doesn't count.
std::vector<size_t> TaskbarPositions(const std::vector<unsigned char>& blob, const std::vector<std::wstring>& keys);

/// App IDs of packaged apps pinned directly ("Claude_pzs8sxrjxfjjc!Claude"): these pins
/// have no .lnk file, only an entry in the Taskband blob.
std::vector<std::wstring> ExtractPinnedAppIds(const std::vector<unsigned char>& blob);

/// "shell:AppsFolder\<aumid>" - the shell item for a packaged app.
std::wstring AppsFolderPath(const std::wstring& aumid);

/// The app's display name from the shell ("Claude"), or empty.
std::wstring AppDisplayName(const std::wstring& aumid);

/// Where Iconger keeps shortcuts it makes for packaged apps
/// (Start menu > Programs > Iconger, so Windows offers "Pin to taskbar" on them).
/// Created on first use unless `create` is false.
std::wstring AppShortcutsFolder(bool create = true);

/// Start menu > Programs > Iconger.lnk: what makes Iconger show up in Windows search.
std::wstring StartMenuShortcutPath();

/// Create or repair the Start menu shortcut so it launches `exe` (the copy that's running,
/// which may have been moved since). Does nothing when it's already right.
bool EnsureStartMenuShortcut(const std::wstring& exe);

/// Delete the Start menu shortcut, if there is one.
void RemoveStartMenuShortcut();

/// Create a shortcut that launches the packaged app `aumid` with a custom icon. It carries
/// the same AppUserModelID, so the running window groups with it on the taskbar.
bool CreateAppShortcut(const std::wstring& lnkPath, const std::wstring& aumid,
                       const std::wstring& iconPath, int iconIndex);

/// The packaged app's own taskbar logo (a 256 px .png inside its install folder), read from
/// the package itself, so it works even when the shell can't draw the app. Empty if none.
std::wstring AppLogoFile(const std::wstring& aumid);

/// Read one .lnk. Returns false if it cannot be loaded.
bool ReadShortcut(const std::wstring& lnkPath, PinnedShortcut& out);

/// Point the shortcut's icon at newIconPath,newIconIndex and save it.
/// An empty newIconPath removes the override so the target's own icon is used.
/// A path with %VARS% is stored the way installers do (EXP_SZ_ICON block), so
/// ReadShortcut returns it unchanged.
bool SetShortcutIcon(const std::wstring& lnkPath, const std::wstring& newIconPath, int newIconIndex);

/// The file the shortcut's icon currently comes from (expanded), plus its index.
/// Falls back to the target when the .lnk has no explicit icon location.
void ResolveShortcutIcon(const PinnedShortcut& sc, std::wstring& path, int& index);
