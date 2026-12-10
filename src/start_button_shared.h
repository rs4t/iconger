#pragma once
// Shared by Iconger and its Start button helper (iconger_start.dll, loaded into Explorer).
// Changing any of these breaks helpers already loaded into a running Explorer.
#include <guiddef.h>

// {15741352-65A1-4AE5-975C-1737ABC4A641}
static const CLSID CLSID_IcongerStartButtonTap = { 0x15741352, 0x65a1, 0x4ae5, { 0x97, 0x5c, 0x17, 0x37, 0xab, 0xc4, 0xa6, 0x41 } };

/// The picture the Start button shows, in %LOCALAPPDATA%\Iconger. No file = the stock icon.
#define STARTBTN_IMAGE_NAME L"start-button.png"
/// Posted to the taskbar windows when the picture changed.
#define STARTBTN_RELOAD_MSG L"Iconger.StartButton.Reload"
/// Set on the taskbar windows by the helper: ATTACHED once it shows (or can show) the
/// picture, BUSY when another program already watches Explorer's XAML and it can't.
#define STARTBTN_PROP L"Iconger.StartButton"
#define STARTBTN_ATTACHED ((HANDLE)1)
#define STARTBTN_BUSY ((HANDLE)2)
