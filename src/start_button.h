#pragma once
#include "icon_adjust.h"
#include "icon_utils.h"
#include <array>
#include <string>

// EXPERIMENTAL: recolouring the Windows 11 Start button.
// Windows has no setting for it, so a small helper (iconger_start.dll, built into the exe)
// is loaded into Explorer. It puts a colour effect on the Start icon Windows draws, so the
// icon and its animations stay Windows' own. The colours are a file in the Iconger folder;
// without it the icon has its own colours. The helper is gone after Explorer restarts, so
// Iconger loads it again (it keeps running in the background for that).

/// Windows 11 (build 22000+): the only taskbar the helper knows.
bool StartButtonSupported();

/// The colour change applied to the Start icon, if any.
bool HasStartButtonColor();
bool LoadStartButtonColor(IconAdjust& out);
/// Save the colours, then load the helper if needed and tell it. False only if they couldn't be saved.
bool SetStartButtonColor(const IconAdjust& adj, std::string& error);
/// Back to Windows' own colours.
void ClearStartButtonColor();
/// "Tint the taskbar with the accent colour": taskbar icons (every app, or the chosen ones)
/// get Windows' accent colour and follow it. Same helper. The Start button counts as an app;
/// tinted, its own colours above wait. Everything here is kept while it's off.
bool HasAccentTint();
/// False if it couldn't be turned on (no accent colour, or the file couldn't be written).
bool SetAccentTint(bool on);
/// While it's on: writes the current accent colour for the helper if it changed. True if it did.
bool UpdateAccentTint();
/// How strongly icons are pulled towards the accent colour, 0..100 (default 70).
float AccentTintStrength();
void SetAccentTintStrength(float percent);
/// Every app (also ones pinned later), or only the chosen ones.
bool AccentTintAll();
void SetAccentTintAll(bool all);
/// Is this taskbar app (see TaskbarAppId) tinted now? / Choose it (for "only chosen").
bool IsAccentTinted(const std::wstring& appId);
void SetAccentTinted(const std::wstring& appId, bool tinted);
/// The app's taskbar ID, as the helper sees its button: the app ID of the shortcut or Store
/// app, else the button the helper saw with this name. Empty if there's none (yet).
std::wstring TaskbarAppId(bool startButton, const std::wstring& aumid, const std::wstring& displayName);
/// The button among `buttons` (lines "id<TAB>name", as the helper writes them) named after `name`.
std::wstring MatchTaskbarButton(const std::string& buttons, const std::wstring& name);

/// Iconger 0.13.0 showed a picture instead; put the icon back to normal if one is left.
void RemoveOldStartButtonPicture();

enum class StartHelper {
    Ready,       // the helper runs in Explorer
    Starting,    // just loaded, not attached yet (or the taskbar is still starting)
    Busy,        // another program already customizes the taskbar the same way: can't run
    NeedsRestart,// the helper of an older Iconger runs in this Explorer: restart Explorer once
    Failed,      // couldn't load it (see error)
};

/// Load the helper into the current Explorer if it isn't there yet. Cheap when it is;
/// loading is tried at most every few seconds. `error` is set for Failed.
StartHelper EnsureStartButtonHelper(std::string& error);

/// A D2D1 colour matrix (5 rows of 4, row by row: out = [r g b a 1] x M) doing what the
/// sliders do: tint, then hue and saturation, then brightness, then contrast. Brightness,
/// contrast and tint match ApplyAdjust; hue and saturation are the usual matrix forms of it.
using ColorMatrix = std::array<float, 20>;
ColorMatrix AdjustColorMatrix(const IconAdjust& adj);
void ApplyColorMatrix(Image& img, const ColorMatrix& m);
/// The accent tint: the editor's tint at `strength` percent towards `accent` (0xAABBGGRR).
ColorMatrix AccentTintMatrix(uint32_t accent, float strength);
/// The accent tint for this taskbar app, if it's tinted now.
bool AccentTintFor(const std::wstring& appId, ColorMatrix& m);

/// The Windows 11 Start logo (four blue squares).
Image StockStartLogo(int size);
/// The logo with the saved colours, as the Start button shows it now.
Image StartButtonPreview(int size);
