#pragma once
#include "icon_utils.h"
#include <string>

// EXPERIMENTAL: a custom icon on the Windows 11 Start button.
// Windows has no setting for it, so a small helper (iconger_start.dll, built into the exe)
// is loaded into Explorer and lays a picture over the Start icon. The picture is a PNG in
// the Iconger folder; without it the stock icon shows. The helper is gone after Explorer
// restarts, so Iconger loads it again (it keeps running in the background for that).

/// Windows 11 (build 22000+): the only taskbar the helper knows.
bool StartButtonSupported();

/// %LOCALAPPDATA%\Iconger\start-button.png
std::wstring StartButtonImagePath();
bool HasStartButtonImage();

enum class StartHelper {
    Ready,    // the helper runs in Explorer and shows the picture
    Starting, // just loaded, not attached yet (or the taskbar is still starting)
    Busy,     // another program already customizes the taskbar the same way: can't run
    Failed,   // couldn't load it (see error)
};

/// Write the picture (square RGBA), then load the helper if needed and tell it.
/// False only if the picture couldn't be saved.
bool SetStartButtonImage(const Image& img, std::string& error);
/// Back to the stock icon.
void ClearStartButtonImage();

/// Load the helper into the current Explorer if it isn't there yet. Cheap when it is;
/// loading is tried at most every few seconds. `error` is set for Failed.
StartHelper EnsureStartButtonHelper(std::string& error);

/// The picture the Start button shows now (the stock logo when there's no custom one).
Image LoadStartButtonImage(int size);

/// The Windows 11 Start logo (four blue squares).
Image StockStartLogo(int size);
