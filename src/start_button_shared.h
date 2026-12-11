#pragma once
// Shared by Iconger and its Start button helper (iconger_start.dll, loaded into Explorer).
// Changing any of these breaks helpers already loaded into a running Explorer.
#include <guiddef.h>

// {15741352-65A1-4AE5-975C-1737ABC4A641}
static const CLSID CLSID_IcongerStartButtonTap = { 0x15741352, 0x65a1, 0x4ae5, { 0x97, 0x5c, 0x17, 0x37, 0xab, 0xc4, 0xa6, 0x41 } };

/// The Start icon's colours, in %LOCALAPPDATA%\Iconger. No file = Windows' own colours.
/// Line 1: the slider values (for Iconger). Line 2: a D2D colour matrix, 20 numbers, row by row.
#define STARTBTN_COLOR_NAME L"start-button-color.txt"
/// "Tint the taskbar with the accent colour", in %LOCALAPPDATA%\Iconger (UTF-8). No file = off.
/// Line 1: a D2D colour matrix, 20 numbers, row by row. Line 2: the strength (for Iconger).
/// Line 3: "on" or "off", then "all" or "chosen". Lines 4+: with "chosen", the taskbar app IDs
/// to tint ("Start" = the Start button). Tinted, the Start colours above wait.
#define TASKBAR_ACCENT_NAME L"taskbar-accent.txt"
/// Written by the helper: the app buttons it sees, one per line: app ID, a tab, the button's name.
#define TASKBAR_BUTTONS_NAME L"taskbar-buttons.txt"
#define TASKBAR_START_ID L"Start"
/// Posted to the taskbar windows when the colours changed.
#define STARTBTN_RELOAD_MSG L"Iconger.StartButton.Reload"
/// Set on the taskbar windows by the helper: ATTACHED once it runs, BUSY when another
/// program already watches Explorer's XAML and it can't. OLD_PICTURE: a helper from 0.13.0
/// (which showed a picture instead) runs in this Explorer; it goes away when Explorer restarts.
#define STARTBTN_PROP L"Iconger.StartButton"
#define STARTBTN_OLD_PICTURE ((HANDLE)1)
#define STARTBTN_BUSY ((HANDLE)2)
#define STARTBTN_ATTACHED ((HANDLE)3) // a helper from 0.13.1/0.13.2: no accent tint
#define STARTBTN_ATTACHED_ACCENT_ALL ((HANDLE)4) // a test build that tinted every app
#define STARTBTN_ATTACHED_ACCENT ((HANDLE)5) // the current helper
