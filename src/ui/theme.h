#pragma once
#include <imgui.h>
#include <string>

// Iconger's own look: calm "ink" greys (tinted slightly blue), one toned orange accent
// (the colour of the tile being swapped in the logo), periwinkle only for experimental
// things, cards with a hairline border, Lucide icons. Dark and light palettes; the
// colours below are filled in by SetDark(). Values: docs/superpowers/specs/2026-12-08-ui-redesign-design.md
namespace theme {

// Palette (current theme)
inline ImU32 bg;            // window
inline ImU32 panel;         // content area (same as bg: the window is flat)
inline ImU32 card;          // card / panel surface
inline ImU32 cardHover;
inline ImU32 border;
inline ImU32 borderStrong;
inline ImU32 accentBg;      // elevated: hover, chips, selected slot
inline ImU32 logoSlot;      // logo's grey tiles
inline ImU32 taskbarBg;     // the taskbar strip on the Pinned page
inline ImU32 primary;       // accent
inline ImU32 primaryHover;
inline ImU32 primarySoft;
inline ImU32 onPrimary;     // text on the accent
inline ImU32 success;
inline ImU32 successSoft;
inline ImU32 warning;
inline ImU32 warningSoft;
inline ImU32 warningBorder;
inline ImU32 danger;
inline ImU32 dangerSoft;
inline ImU32 violet;        // experimental
inline ImU32 violetSoft;
inline ImU32 text;
inline ImU32 textDim;
inline ImU32 textSecondary;
inline ImU32 textMuted;
inline ImU32 overlay;       // white in dark mode, black in light: hover tints, knob shadows
inline ImU32 knobFill;      // slider / toggle knob

/// Fill the palette above with the dark or the light theme.
void SetDark(bool dark);
bool IsDark();
/// Windows' app theme (Settings > Personalization > Colours). True = dark.
bool SystemUsesDarkTheme();
/// "system" / "light" / "dark" (Settings::theme) -> dark?
bool ResolveDark(const std::wstring& setting);

/// Same colour as bg, for Win32 (window brush, DWM border) as a COLORREF (0x00BBGGRR).
unsigned long BgColorRef();
unsigned long BorderColorRef();

// Fonts (ImGui 1.92 atlas is dynamic, so one ImFont serves every size)
struct Fonts {
    ImFont* regular = nullptr;
    ImFont* semibold = nullptr;
    ImFont* bold = nullptr;
};
extern Fonts fonts;

inline constexpr float fontBody  = 15.0f;
inline constexpr float fontSmall = 13.0f;
inline constexpr float fontH2    = 17.0f;
inline constexpr float fontH1    = 24.0f;

/// Loads Segoe UI (+ Lucide icons, + CJK fallback when available).
void LoadFonts();
/// After the ImGui context is gone: forget the fonts and let go of the font data they used.
void UnloadFonts();

/// Rebuild the ImGui style for a DPI scale (1.0 = 96 dpi).
void ApplyStyle(float dpiScale);

/// Current DPI scale; use S() for every hard-coded pixel size.
float Scale();
inline float S(float px) { return px * Scale(); }

} // namespace theme

// Lucide glyphs (lucide-static 1.48.0 codepoints, see CMakeLists.txt)
#define ICON_PIN            "\uE259"
#define ICON_HISTORY        "\uE1F5"
#define ICON_SETTINGS       "\uE154"
#define ICON_REFRESH        "\uE145"
#define ICON_FOLDER_OPEN    "\uE247"
#define ICON_SEARCH         "\uE151"
#define ICON_CHECK          "\uE06C"
#define ICON_X              "\uE1B2"
#define ICON_ALERT          "\uE193"
#define ICON_INFO           "\uE0F9"
#define ICON_CIRCLE_CHECK   "\uE226"
#define ICON_CIRCLE_X       "\uE084"
#define ICON_IMAGE          "\uE0F6"
#define ICON_IMAGE_PLUS     "\uE1F7"
#define ICON_UNDO           "\uE2A1"
#define ICON_EXTERNAL       "\uE0B9"
#define ICON_UPLOAD         "\uE19E"
#define ICON_APP_WINDOW     "\uE426"
#define ICON_PACKAGE        "\uE129"
#define ICON_POWER          "\uE140"
#define ICON_CHEVRON_RIGHT  "\uE06F"
#define ICON_CHEVRON_DOWN   "\uE06D"
#define ICON_CODE           "\uE206"
#define ICON_ROTATE_CCW     "\uE148"
#define ICON_ARCHIVE        "\uE041"
#define ICON_MONITOR_COG    "\uE603"
#define ICON_ARROW_LEFT     "\uE048"
#define ICON_ARROW_RIGHT    "\uE049"
#define ICON_LOADER         "\uE10A"
#define ICON_FILE_IMAGE     "\uE31C"
#define ICON_TRASH          "\uE18E"
#define ICON_SLIDERS        "\uE29A"
#define ICON_DOWNLOAD       "\uE0B2"
#define ICON_SPARKLES       "\uE412"
#define ICON_WAND           "\uE357"
#define ICON_SUN            "\uE178"
#define ICON_MOON           "\uE11E"
#define ICON_PALETTE        ""
#define ICON_SUN_MOON       "\uE2B2"
