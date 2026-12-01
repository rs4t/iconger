#pragma once
#include "icon_utils.h"
#include <cstdint>
#include <string>
#include <vector>

// Free online icon libraries, searched by app name and downloaded on demand.
// Everything is cached in %LOCALAPPDATA%\Iconger\cache, so each file is fetched once.
// All functions here block: call them from worker threads.

// Order = preference when matches score the same.
// The chosen style is saved by name (Settings::iconStyle), so new ones can go anywhere.
enum class IconLibrary {
    Dashboard,   // homarr-labs/dashboard-icons: full-colour app logos, PNG (Apache-2.0)
    Logos,       // gilbarbara/logos (SVG Logos): full-colour brand logos, SVG (CC0)
    WhiteSur,    // WhiteSur icon theme: macOS Big Sur style, SVG (GPL-3.0)
    Fluent,      // Fluent icon theme: Windows 11 style, SVG (GPL-3.0)
    Papirus,     // Papirus icon theme: flat desktop-app icons, SVG (GPL-3.0)
    Tela,        // Tela icon theme: flat, rounded, SVG (GPL-3.0)
    Candy,       // Candy icons: neon gradients, SVG (GPL-3.0)
    Arcticons,   // Arcticons: line-art app icons, SVG (CC BY-SA 4.0)
    SimpleIcons, // simple-icons: brand marks, drawn white on a brand-coloured tile (CC0)
    CoreUIBrands,      // coreui-icons brand set: one-colour brand marks, SVG (CC0)
    FontAwesomeBrands, // Font Awesome Free brands: one-colour brand marks, SVG (CC BY 4.0)
    BoxIconsLogos,     // Boxicons logos: one-colour brand marks, SVG (CC BY 4.0)
    Count
};

/// One-colour glyphs: shown on a tile whose shape and colour can be changed (like Simple Icons).
bool IsGlyphLibrary(IconLibrary lib);
const char* LibraryName(IconLibrary lib);
/// The library a search text names ("Candy", "simple icons", "dashboard"), or -1.
/// Whole names only, so typing "cand" on the way to "candle" doesn't switch styles.
int LibraryFromName(const std::string& text);

struct LibraryIcon {
    IconLibrary lib = IconLibrary::Dashboard;
    std::string name;       // file name without extension / slug
    std::string title;      // human name (Simple Icons), name without a file prefix ("cib-"), else empty
    uint32_t brandRgb = 0;  // 0xRRGGBB tile colour of glyph libraries: the brand's (Simple Icons) or a neutral one
    std::vector<std::string> aliases;

    std::string Url() const;
    /// Unique, file-name safe id ("papirus-firefox").
    std::string Id() const;
};

// ---- network --------------------------------------------------------------
bool HttpGet(const std::string& url, std::vector<uint8_t>& out, std::string& error);
/// Cached GET. maxAgeHours < 0 = keep forever. A stale copy is used if the network fails.
bool CachedGet(const std::string& url, int maxAgeHours, std::vector<uint8_t>& out, std::string& error);

// ---- index + search -----------------------------------------------------------
class IconIndex {
public:
    /// Downloads (or reads cached) indexes of all libraries. Succeeds if at least one loads.
    bool Load(std::string& error);
    bool Empty() const { return m_icons.empty(); }
    size_t Size() const { return m_icons.size(); }

    /// Best matches for any of the queries (app name, exe name, search text), best first,
    /// at most perLibrary from any one library so every style gets a look-in.
    /// onlyLib >= 0 (an IconLibrary): matches from that library alone, up to `limit`.
    std::vector<LibraryIcon> Search(const std::vector<std::string>& queries, size_t limit, size_t perLibrary = 6,
                                    int onlyLib = -1) const;
    /// Every icon of one library, by name (to browse a whole style).
    std::vector<LibraryIcon> All(IconLibrary lib) const;

    // Parsers, public for tests.
    static std::vector<LibraryIcon> ParseDashboardTree(const std::string& json);
    static std::vector<LibraryIcon> ParseSimpleIcons(const std::string& json);
    /// GitHub "git/trees" listing of an icon theme's apps folder.
    static std::vector<LibraryIcon> ParseGitHubTree(const std::string& json, IconLibrary lib);
    void AddForTests(std::vector<LibraryIcon> icons);

private:
    std::vector<LibraryIcon> m_icons;
};

/// Lower-case letters and digits only: "Visual Studio Code" -> "visualstudiocode".
std::string NormalizeName(const std::string& s);

// ---- rendering ------------------------------------------------------------------
/// Download (cached) and render at size x size.
bool FetchLibraryIcon(const LibraryIcon& icon, int size, Image& out, std::string& error);

/// Rasterise SVG text centred in a size x size transparent square.
/// forceColor != 0 paints every shape in that colour (0xAABBGGRR).
bool RenderSvg(const std::string& svg, int size, Image& out, uint32_t forceColor = 0);

/// Background of a Simple Icons glyph.
enum class TileShape { RoundedSquare, Circle, None };

/// Simple Icons style: the glyph on a tile of colour `rgb` (0xRRGGBB), white or dark to
/// stay readable. With TileShape::None there's no tile and the glyph itself takes `rgb`.
Image MakeBrandTile(const std::string& glyphSvg, uint32_t rgb, int size, TileShape shape = TileShape::RoundedSquare);

/// The SVG text of a library icon (downloaded and cached; theme symlinks followed).
/// False for Dashboard Icons, which are PNGs.
bool FetchLibrarySvg(const LibraryIcon& icon, std::string& svg, std::string& error);
