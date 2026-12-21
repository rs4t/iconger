// Iconger core tests. Plain asserts, no framework: returns non-zero on failure.
// Everything runs in a temp folder; the real pinned folder is never touched.
#include "app_paths.h"
#include "icon_adjust.h"
#include "icon_backup.h"
#include "icon_utils.h"
#include "online_icons.h"
#include "shell_link.h"
#include "updater.h"
#include "window_icons.h"
#include "setup_file.h"
#include "settings.h"
#include "start_button.h"
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <stb_image_write.h>

using Microsoft::WRL::ComPtr;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

static std::wstring g_tmp;

// Wine's stand-ins for some shell APIs accept writes without keeping them.
static bool RunningOnWine()
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
}

static bool HasOpaquePixel(const Image& img)
{
    for (size_t i = 3; i < img.rgba.size(); i += 4) if (img.rgba[i] > 200) return true;
    return false;
}

static void TestExtractSystemIcon()
{
    Image img;
    CHECK(LoadIconImage(ExpandEnv(L"%SystemRoot%\\System32\\shell32.dll"), 3, 64, img));
    CHECK(img.w == 64 && img.h == 64);
    CHECK(HasOpaquePixel(img)); // the old HICON->texture path produced alpha 0 everywhere
    CHECK(CountIcons(ExpandEnv(L"%SystemRoot%\\System32\\shell32.dll")) > 100);
}

static void TestSquareResize()
{
    Image wide;
    wide.w = 40; wide.h = 20;
    wide.rgba.assign(40 * 20 * 4, 255);
    Image sq = MakeSquareResized(wide, 16);
    CHECK(sq.w == 16 && sq.h == 16);
    CHECK(sq.rgba[3] == 0);                          // top-left is padding
    CHECK(sq.rgba[(8 * 16 + 8) * 4 + 3] == 255);     // centre is image
}

static void TestImportPngUnicodePath()
{
    // red 300x200 PNG with a non-ASCII name (stbi_load(path) used to fail on these)
    std::vector<uint8_t> px(300 * 200 * 4);
    for (size_t i = 0; i < px.size(); i += 4) { px[i] = 255; px[i + 1] = 0; px[i + 2] = 0; px[i + 3] = 255; }
    std::wstring png = g_tmp + L"\\тест-ïcon.png";
    CHECK(stbi_write_png(WideToUtf8(png).c_str(), 300, 200, 4, px.data(), 300 * 4) != 0);

    std::string err;
    std::wstring ico = ImportIconFile(png, err);
    CHECK(!ico.empty());
    CHECK(ico.rfind(IconsDir(), 0) == 0);

    for (int size : { 16, 32, 48, 256 }) {
        HICON h = (HICON)LoadImageW(nullptr, ico.c_str(), IMAGE_ICON, size, size, LR_LOADFROMFILE);
        CHECK(h != nullptr);
        if (h) DestroyIcon(h);
    }
    Image back;
    CHECK(LoadIconImage(ico, 0, 48, back));
    CHECK(back.w == 48);
    size_t mid = ((size_t)24 * 48 + 24) * 4;
    CHECK(back.rgba.size() > mid && back.rgba[mid] > 200 && back.rgba[mid + 1] < 50);

    // importing the same content again reuses the file
    CHECK(ImportIconFile(png, err) == ico);
    CHECK(ImportIconFile(g_tmp + L"\\missing.png", err).empty());
}

static std::wstring MakeShortcut(const std::wstring& name, const wchar_t* iconLoc, int iconIdx)
{
    ComPtr<IShellLinkW> link;
    CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    link->SetPath(ExpandEnv(L"%SystemRoot%\\System32\\notepad.exe").c_str());
    if (iconLoc) link->SetIconLocation(iconLoc, iconIdx);
    ComPtr<IPersistFile> file;
    link.As(&file);
    std::wstring path = g_tmp + L"\\" + name + L".lnk";
    file->Save(path.c_str(), TRUE);
    return path;
}

static DWORD LinkFlags(const std::wstring& lnk)
{
    ComPtr<IShellLinkW> link;
    CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    ComPtr<IPersistFile> file;
    link.As(&file);
    file->Load(lnk.c_str(), STGM_READ);
    ComPtr<IShellLinkDataList> data;
    link.As(&data);
    DWORD flags = 0;
    data->GetFlags(&flags);
    return flags;
}

static void TestShortcutIconRoundTrip()
{
    const wchar_t* envIcon = L"%SystemRoot%\\System32\\shell32.dll";
    std::wstring lnk = MakeShortcut(L"Env Icon App", envIcon, 12);

    PinnedShortcut sc;
    CHECK(ReadShortcut(lnk, sc));
    CHECK(sc.displayName == L"Env Icon App");
    CHECK(sc.iconIndex == 12);
    CHECK(_wcsicmp(ExpandEnv(sc.iconPath).c_str(), ExpandEnv(envIcon).c_str()) == 0);
    CHECK(sc.targetPath.find(L"notepad.exe") != std::wstring::npos);

    std::wstring newIcon = ExpandEnv(L"%SystemRoot%\\System32\\imageres.dll");
    CHECK(SetShortcutIcon(lnk, newIcon, 5));
    CHECK(ReadShortcut(lnk, sc));
    CHECK(_wcsicmp(ExpandEnv(sc.iconPath).c_str(), newIcon.c_str()) == 0);
    CHECK(sc.iconIndex == 5);
    CHECK(!(LinkFlags(lnk) & SLDF_HAS_EXP_ICON_SZ)); // a plain path drops the %VARS% block

    // restoring a backed-up "%VARS%" path gives back exactly that text, not its expansion
    CHECK(SetShortcutIcon(lnk, envIcon, 12));
    CHECK(ReadShortcut(lnk, sc));
    CHECK(sc.iconPath == envIcon && sc.iconIndex == 12);
    CHECK(LinkFlags(lnk) & SLDF_HAS_EXP_ICON_SZ);
    CHECK(SetShortcutIcon(lnk, newIcon, 5));
    CHECK(ReadShortcut(lnk, sc));

    std::wstring resolved; int idx = -1;
    ResolveShortcutIcon(sc, resolved, idx);
    CHECK(_wcsicmp(resolved.c_str(), newIcon.c_str()) == 0 && idx == 5);

    // clearing the override falls back to the target
    CHECK(SetShortcutIcon(lnk, L"", 0));
    CHECK(ReadShortcut(lnk, sc));
    CHECK(sc.iconPath.empty());
    CHECK(!(LinkFlags(lnk) & SLDF_HAS_EXP_ICON_SZ));
    ResolveShortcutIcon(sc, resolved, idx);
    CHECK(resolved == sc.targetPath && idx == 0);
}

static void TestLeftoverDetection()
{
    // "Firefox (2).lnk" as UTF-16 at an odd offset inside some PIDL noise
    std::vector<unsigned char> blob = { 0x14, 0x00, 0x1f, 0x80 };
    std::wstring name = L"Firefox (2).lnk";
    blob.push_back(0x07);
    for (wchar_t c : name) { blob.push_back((unsigned char)(c & 0xff)); blob.push_back((unsigned char)(c >> 8)); }
    blob.insert(blob.end(), { 0, 0, 0x22 });
    auto onTaskbar = [](const std::vector<unsigned char>& b, const std::wstring& n) { return FilesOnTaskbar(b, { n })[0]; };
    CHECK(onTaskbar(blob, L"Firefox (2).lnk"));
    CHECK(onTaskbar(blob, L"FIREFOX (2).LNK"));
    CHECK(!onTaskbar(blob, L"Firefox.lnk"));
    CHECK(!onTaskbar({}, L"Firefox.lnk"));

    // "Code.lnk" sits inside "Visual Studio Code.lnk", and the byte before a name can be a letter
    auto addName = [](std::vector<unsigned char>& b, const std::wstring& n) {
        b.insert(b.end(), { 0x41, 0x00 }); // 'A' right before the name, as in real blobs
        for (wchar_t c : n) { b.push_back((unsigned char)(c & 0xff)); b.push_back((unsigned char)(c >> 8)); }
        b.insert(b.end(), { 0, 0 });
    };
    std::vector<unsigned char> vsc;
    addName(vsc, L"Visual Studio Code.lnk");
    std::vector<bool> live = FilesOnTaskbar(vsc, { L"Code.lnk", L"Visual Studio Code.lnk" });
    CHECK(!live[0] && live[1]);
    addName(vsc, L"Code.lnk");
    live = FilesOnTaskbar(vsc, { L"Code.lnk", L"Visual Studio Code.lnk" });
    CHECK(live[0] && live[1]);

    // taskbar order = where each name (or packaged app ID) first appears in the blob
    std::vector<unsigned char> order;
    order.push_back(0x07); // odd offset for the first one
    addName(order, L"Zed.lnk");
    addName(order, L"Visual Studio Code.lnk");
    addName(order, L"Claude_pzs8sxrjxfjjc!Claude");
    addName(order, L"Code.lnk");
    std::vector<size_t> pos = TaskbarPositions(order, { L"code.lnk", L"Claude_pzs8sxrjxfjjc!Claude", L"ZED.lnk",
                                                        L"Visual Studio Code.lnk", L"Missing.lnk" });
    CHECK(pos[2] < pos[3] && pos[3] < pos[1] && pos[1] < pos[0]); // Zed, VS Code, Claude, Code
    CHECK(pos[4] == SIZE_MAX);

    PinnedShortcut sc;
    std::wstring lnk = MakeShortcut(L"Some App (2)", nullptr, 0);
    CHECK(ReadShortcut(lnk, sc) && sc.displayName == L"Some App");
    lnk = MakeShortcut(L"Tool (beta)", nullptr, 0);
    CHECK(ReadShortcut(lnk, sc) && sc.displayName == L"Tool (beta)");
}

static void TestPackagedApps()
{
    // Taskband entries hold the app ID as UTF-16 among other bytes
    std::vector<unsigned char> blob = { 0x31, 0x00, 0x21, 0x00 }; // a stray "1!" must not match
    for (const wchar_t* s : { L"x Claude_pzs8sxrjxfjjc!Claude ", L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App" }) {
        for (const wchar_t* c = s; *c; ++c) { blob.push_back((unsigned char)(*c & 0xff)); blob.push_back((unsigned char)(*c >> 8)); }
        blob.push_back(0); blob.push_back(0);
    }
    auto ids = ExtractPinnedAppIds(blob);
    CHECK(ids.size() == 2);
    CHECK(!ids.empty() && ids[0] == L"Claude_pzs8sxrjxfjjc!Claude");
    CHECK(ids.size() > 1 && ids[1] == L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App");

    // Windows Settings is a packaged app on every Windows 10/11 install
    const std::wstring settings = L"windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel";
    CHECK(!AppDisplayName(settings).empty());
    CHECK(AppDisplayName(L"Nope_0000000000000!Nothing").empty());

    std::wstring lnk = g_tmp + L"\\Settings app.lnk";
    std::wstring ico = ExpandEnv(L"%SystemRoot%\\System32\\shell32.dll");
    CHECK(CreateAppShortcut(lnk, settings, ico, 21));
    PinnedShortcut sc;
    CHECK(ReadShortcut(lnk, sc));
    CHECK(sc.aumid == settings);            // groups with the running app on the taskbar
    // the taskbar's own resolver gives the shortcut's ID, whatever its target path (issue #5)
    if (!RunningOnWine()) CHECK(_wcsicmp(TaskbarAppIdForShortcut(lnk).c_str(), settings.c_str()) == 0);
    if (!RunningOnWine()) CHECK(!TaskbarAppIdForProcess(GetCurrentProcessId()).empty());
    CHECK(sc.iconIndex == 21 && _wcsicmp(ExpandEnv(sc.iconPath).c_str(), ico.c_str()) == 0);
    Image img;
    CHECK(LoadShellItemImage(AppsFolderPath(settings), 64, img) && HasOpaquePixel(img));

    // its logo straight from the package (what a restored Store pin gets as its icon file)
    std::wstring logo = AppLogoFile(settings);
    CHECK(FileExists(logo) && LowerExt(logo) == L".png");
    CHECK(AppLogoFile(L"Nope_0000000000000!Nothing").empty());
}

static void TestAdjust()
{
    Image img;
    img.w = 2; img.h = 1;
    img.rgba = { 255, 0, 0, 255,   40, 90, 200, 0 }; // red, plus a fully transparent pixel

    IconAdjust none;
    CHECK(none.IsIdentity());
    Image same = img;
    ApplyAdjust(same, none);
    CHECK(same.rgba == img.rgba);

    IconAdjust gray;
    gray.saturation = 0;
    Image g = img;
    ApplyAdjust(g, gray);
    CHECK(g.rgba[0] == g.rgba[1] && g.rgba[1] == g.rgba[2]);
    CHECK(g.rgba[3] == 255);
    CHECK(g.rgba[4] == 40 && g.rgba[7] == 0); // transparent pixels untouched

    IconAdjust hue;
    hue.hue = 120; // red -> green
    Image h = img;
    ApplyAdjust(h, hue);
    CHECK(h.rgba[1] > 240 && h.rgba[0] < 15 && h.rgba[2] < 15);

    IconAdjust bright;
    bright.brightness = 100;
    Image b = img;
    ApplyAdjust(b, bright);
    CHECK(b.rgba[0] == 255 && b.rgba[1] == 255 && b.rgba[2] == 255);

    IconAdjust tint;
    tint.tintAmount = 100;
    tint.tintColor = 0xFFFF0000; // ABGR: pure blue
    Image t = img;
    ApplyAdjust(t, tint);
    CHECK(t.rgba[2] > t.rgba[0] && t.rgba[2] > t.rgba[1]);

    CHECK(hue.Key() != gray.Key() && none.Key() == IconAdjust().Key());
}

static void TestIconLibraries()
{
    auto dash = IconIndex::ParseDashboardTree(R"({"png":["obsidian.png","firefox.png","firefox-dark.png","notes.png"],"svg":["x.svg"]})");
    CHECK(dash.size() == 4 && dash[0].name == "obsidian");
    CHECK(dash[0].Url().find("/png/obsidian.png") != std::string::npos);

    auto simple = IconIndex::ParseSimpleIcons(
        R"([{"title":"Obsidian","slug":"obsidian","hex":"7C3AED"},{"title":"Visual Studio Code","slug":"visualstudiocode","hex":"007ACC","aliases":{"aka":["VS Code"]}}])");
    CHECK(simple.size() == 2 && simple[0].brandRgb == 0x7C3AED);
    CHECK(simple[1].aliases.size() == 1);
    // entries of the wrong shape are skipped instead of throwing
    auto odd = IconIndex::ParseSimpleIcons(
        R"([{"title":5,"hex":"000000"},{"title":"A","hex":null},{"title":"Ok","slug":7,"hex":"FFFFFF","aliases":["x"]}])");
    CHECK(odd.size() == 1 && odd[0].name == "ok");

    auto pap = IconIndex::ParseGitHubTree(
        R"({"sha":"x","tree":[{"path":"obsidian.svg","mode":"100644"},{"path":"md.obsidian.Obsidian.svg","mode":"120000"},{"path":"readme.txt"}]})", IconLibrary::Papirus);
    CHECK(pap.size() == 2);
    CHECK(IconIndex::ParseDashboardTree("not json").empty());

    IconIndex idx;
    idx.AddForTests(dash);
    idx.AddForTests(pap);
    idx.AddForTests(simple);
    auto hits = idx.Search({ "Obsidian", "Obsidian.exe" }, 10);
    CHECK(hits.size() >= 3);
    CHECK(!hits.empty() && NormalizeName(hits[0].name) == "obsidian");
    bool hasSimple = false, hasPapirusAlias = false;
    for (const auto& h : hits) {
        hasSimple |= h.lib == IconLibrary::SimpleIcons;
        hasPapirusAlias |= h.name == "md.obsidian.Obsidian";
    }
    CHECK(hasSimple && hasPapirusAlias);
    CHECK(idx.Search({ "VS Code" }, 5).size() == 1);           // via alias
    CHECK(idx.Search({ "Code" }, 5).size() >= 1);              // substring of visualstudiocode
    CHECK(idx.Search({ "zzzz-nothing" }, 5).empty());
    auto ff = idx.Search({ "firefox" }, 5);
    CHECK(ff.size() == 2 && ff[0].name == "firefox");          // plain before -dark variant

    // one style only (issue #1): matches from that library alone, and its whole list
    auto papOnly = idx.Search({ "Obsidian" }, 10, 6, (int)IconLibrary::Papirus);
    CHECK(papOnly.size() == 2);
    for (const auto& h : papOnly) CHECK(h.lib == IconLibrary::Papirus);
    auto all = idx.All(IconLibrary::Papirus);
    CHECK(all.size() == 2 && all[0].name == "md.obsidian.Obsidian" && all[1].name == "obsidian"); // by name
    CHECK(idx.All(IconLibrary::Candy).empty());
    CHECK(LibraryFromName("Candy") == (int)IconLibrary::Candy);
    CHECK(LibraryFromName("simple icons") == (int)IconLibrary::SimpleIcons);
    CHECK(LibraryFromName("Dashboard") == (int)IconLibrary::Dashboard);
    CHECK(LibraryFromName("cand") == -1 && LibraryFromName("Firefox") == -1 && LibraryFromName("") == -1);
    CHECK(LibraryFromName("Font Awesome") == (int)IconLibrary::FontAwesomeBrands && LibraryFromName("font") == -1);

    // logo sets from GitHub: "cib-spotify" is found as "spotify", glyph sets get a tile colour
    auto cib = IconIndex::ParseGitHubTree(R"({"tree":[{"path":"cib-spotify.svg"},{"path":"cib-mozilla-firefox.svg"}]})",
                                          IconLibrary::CoreUIBrands);
    CHECK(cib.size() == 2 && cib[0].title == "spotify" && cib[0].brandRgb != 0);
    CHECK(cib[0].Url() == "https://cdn.jsdelivr.net/gh/coreui/coreui-icons@main/svg/brand/cib-spotify.svg");
    IconIndex logoIdx;
    logoIdx.AddForTests(cib);
    auto sp = logoIdx.Search({ "Spotify" }, 5);
    CHECK(sp.size() == 1 && sp[0].name == "cib-spotify");
    CHECK(IsGlyphLibrary(IconLibrary::Arcticons) && !IsGlyphLibrary(IconLibrary::Logos));
    // SVG Logos: the square "-icon" symbol replaces the wide wordmark of the same brand
    auto logos = IconIndex::ParseGitHubTree(
        R"({"tree":[{"path":"spotify.svg"},{"path":"spotify-icon.svg"},{"path":"rust.svg"}]})", IconLibrary::Logos);
    CHECK(logos.size() == 2 && logos[0].name == "spotify-icon" && logos[0].title == "spotify" && logos[1].name == "rust");

    Image svg;
    CHECK(RenderSvg(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10"><rect x="0" y="0" width="10" height="10" fill="#ff0000"/></svg>)", 32, svg));
    CHECK(svg.w == 32 && svg.rgba[(16 * 32 + 16) * 4] > 240 && svg.rgba[(16 * 32 + 16) * 4 + 3] == 255);
    CHECK(!RenderSvg("<nope>", 32, svg));

    Image tile = MakeBrandTile(R"(<svg viewBox="0 0 24 24"><path d="M4 4h16v16H4z"/></svg>)", 0x7C3AED, 64);
    CHECK(tile.w == 64 && tile.rgba[3] == 0);                                  // rounded corner is clear
    const uint8_t* mid = &tile.rgba[(32 * 64 + 32) * 4];
    CHECK(mid[0] > 240 && mid[1] > 240 && mid[2] > 240);                      // white glyph in the middle
    const uint8_t* edge = &tile.rgba[(32 * 64 + 6) * 4];
    CHECK(edge[0] == 0x7C && edge[1] == 0x3A && edge[2] == 0xED && edge[3] > 200); // brand colour on the rim
}

// Real downloads; opt-in so the default test run never needs the internet.
static void TestIconLibrariesOnline()
{
    char v[8] = {};
    if (!GetEnvironmentVariableA("ICONGER_NET_TESTS", v, sizeof(v)) || v[0] != '1') return;
    IconIndex idx;
    std::string err;
    CHECK(idx.Load(err));
    std::printf("online index: %zu icons %s\n", idx.Size(), err.c_str());
    int libs[(int)IconLibrary::Count] = {};
    std::vector<Image> sheet;
    for (const char* app : { "Obsidian", "Firefox", "Discord", "Spotify" }) {
        for (const auto& h : idx.Search({ app }, 40, 2)) {
            ++libs[(int)h.lib];
            Image img;
            std::string e;
            bool ok = FetchLibraryIcon(h, 64, img, e);
            std::printf("  %-8s %-15s %-32s %s\n", app, LibraryName(h.lib), h.name.c_str(), ok ? "ok" : e.c_str());
            CHECK(ok && img.w == 64 && HasOpaquePixel(img));
            if (ok) sheet.push_back(img);
        }
    }
    for (int l = 0; l < (int)IconLibrary::Count; ++l) CHECK(libs[l] > 0); // every library contributes

    // contact sheet for eyeballing the renders: %TEMP%\iconger-online-sheet.png
    if (!sheet.empty()) {
        const int cols = 14, cell = 72;
        const int rows = (int)(sheet.size() + cols - 1) / cols;
        std::vector<uint8_t> px((size_t)cols * cell * rows * cell * 4, 0);
        for (size_t k = 0; k < sheet.size(); ++k)
            for (int y = 0; y < 64; ++y)
                memcpy(&px[(((k / cols) * cell + 4 + y) * cols * cell + (k % cols) * cell + 4) * 4],
                       &sheet[k].rgba[(size_t)y * 64 * 4], 64 * 4);
        char tmp[MAX_PATH];
        GetTempPathA(MAX_PATH, tmp);
        stbi_write_png((std::string(tmp) + "iconger-online-sheet.png").c_str(), cols * cell, rows * cell, 4,
                       px.data(), cols * cell * 4);
    }
}

static void TestThemeSetting()
{
    Settings s;
    s.Load();
    CHECK(s.theme == L"system"); // default when settings.ini doesn't have it
    s.theme = L"light";
    s.Save();
    Settings t;
    t.Load();
    CHECK(t.theme == L"light");
    WritePrivateProfileStringW(L"iconger", L"theme", L"purple", (DataDir() + L"\\settings.ini").c_str());
    Settings u;
    u.Load();
    CHECK(u.theme == L"system"); // unknown values fall back to following Windows
}

static void TestBackup()
{
    IconBackup b;
    b.Load();
    CHECK(b.Entries().empty());
    b.RecordIfMissing(L"C:\\x\\Ünïcode App.lnk", { L"%SystemRoot%\\a.dll", 7 });
    b.RecordIfMissing(L"C:\\x\\ünïcode app.lnk", { L"second.ico", 0 }); // first one wins
    b.RecordIfMissing(L"C:\\x\\NoIcon.lnk", { L"", 0 });
    CHECK(b.Save());

    IconBackup c;
    c.Load();
    CHECK(c.Entries().size() == 2);
    const IconBackupEntry* e = c.Get(L"D:\\elsewhere\\ÜNÏCODE APP.lnk");
    CHECK(e && e->iconPath == L"%SystemRoot%\\a.dll" && e->iconIndex == 7);
    e = c.Get(L"NoIcon.lnk");
    CHECK(e && e->iconPath.empty());
    c.Remove(L"NoIcon.lnk");
    CHECK(c.Save());
    IconBackup d;
    d.Load();
    CHECK(d.Entries().size() == 1 && !d.Has(L"NoIcon.lnk"));
}

static void TestUpdater()
{
    int v[3];
    CHECK(ParseVersion("v0.4.1", v) && v[0] == 0 && v[1] == 4 && v[2] == 1);
    CHECK(ParseVersion("12.0.30", v) && v[0] == 12 && v[2] == 30);
    CHECK(!ParseVersion("0.4", v) && !ParseVersion("0.4.1-beta", v) && !ParseVersion("", v) && !ParseVersion("v.1.2", v));
    CHECK(IsNewerVersion("0.4.2", "0.4.1"));
    CHECK(IsNewerVersion("v0.10.0", "0.9.9")); // numeric, not text order
    CHECK(IsNewerVersion("1.0.0", "0.99.99"));
    CHECK(!IsNewerVersion("0.4.1", "0.4.1"));
    CHECK(!IsNewerVersion("0.4.0", "0.4.1"));
    CHECK(!IsNewerVersion("garbage", "0.4.1"));

    const char* json = R"({"tag_name":"v0.5.0","html_url":"https://github.com/rs4t/iconger/releases/tag/v0.5.0",
        "draft":false,"prerelease":false,"body":"## New\n- things",
        "assets":[{"name":"notes.txt","browser_download_url":"https://github.com/x/notes.txt","size":3},
                  {"name":"iconger.exe","size":2408448,"digest":"sha256:ABCDEF",
                   "browser_download_url":"https://github.com/rs4t/iconger/releases/download/v0.5.0/iconger.exe"}]})";
    ReleaseInfo rel;
    CHECK(ParseLatestRelease(json, rel));
    CHECK(rel.version == "0.5.0" && rel.exeSize == 2408448 && rel.sha256 == "abcdef");
    CHECK(rel.exeUrl == "https://github.com/rs4t/iconger/releases/download/v0.5.0/iconger.exe");
    CHECK(rel.notes == "## New\n- things" && rel.pageUrl.find("v0.5.0") != std::string::npos);
    CHECK(!ParseLatestRelease(R"({"tag_name":"v0.5.0","assets":[]})", rel));                     // no exe
    CHECK(!ParseLatestRelease(R"({"tag_name":"v0.5.0","draft":true,"assets":[]})", rel));
    CHECK(!ParseLatestRelease(R"({"tag_name":"v0.5.0","assets":[{"name":"iconger.exe",
        "browser_download_url":"https://evil.example/iconger.exe"}]})", rel));                     // only from GitHub
    CHECK(!ParseLatestRelease("not json", rel));

    CHECK(Sha256Hex({ 'a', 'b', 'c' }) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    std::vector<uint8_t> exe(4096, 0x90);
    exe[0] = 'M'; exe[1] = 'Z';
    ReleaseInfo want;
    want.exeSize = exe.size();
    want.sha256 = Sha256Hex(exe);
    std::string err;
    CHECK(VerifyDownload(exe, want, err));
    std::vector<uint8_t> html(4096, 'x'); // e.g. an error page instead of the file
    CHECK(!VerifyDownload(html, want, err));
    want.exeSize = 5000;
    CHECK(!VerifyDownload(exe, want, err));
    want.exeSize = exe.size();
    exe[100] ^= 1;
    CHECK(!VerifyDownload(exe, want, err));

    // swap: the target becomes the new file, the old one is kept as .old until cleanup
    std::wstring target = g_tmp + L"\\app.exe", fresh = g_tmp + L"\\app.exe.new";
    auto write = [](const std::wstring& path, const char* text) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        DWORD w = 0;
        WriteFile(h, text, (DWORD)strlen(text), &w, nullptr);
        CloseHandle(h);
    };
    auto read = [](const std::wstring& path) {
        std::vector<uint8_t> b;
        ReadWholeFile(path, b);
        return std::string(b.begin(), b.end());
    };
    write(target, "old");
    write(fresh, "new");
    CHECK(SwapInUpdate(fresh, target, err));
    CHECK(read(target) == "new" && read(target + L".old") == "old" && !FileExists(fresh));
    CleanupAfterUpdate(target);
    CHECK(!FileExists(target + L".old") && FileExists(target));
    // a missing download leaves the target untouched
    CHECK(!SwapInUpdate(g_tmp + L"\\missing.new", target, err));
    CHECK(read(target) == "new");
}

static void TestWindowIcons()
{
    WindowIconRules r;
    r.Load();
    CHECK(r.All().empty());
    r.Set(L"C:\\Program Files\\Discord\\Discord.exe", L"C:\\icons\\d.ico");
    r.Set(L"C:\\apps\\Ünïcode.exe", L"C:\\icons\\u.ico");
    CHECK(r.Save());
    WindowIconRules back;
    back.Load();
    CHECK(back.All().size() == 2);
    const std::wstring* ico = back.Get(L"c:\\program files\\DISCORD\\discord.EXE"); // case-insensitive
    CHECK(ico && *ico == L"C:\\icons\\d.ico");
    back.Remove(L"C:\\APPS\\ÜNÏCODE.EXE");
    CHECK(back.All().size() == 1 && !back.Get(L"C:\\apps\\Ünïcode.exe"));

    // a hidden window has no taskbar button; the program's name comes from its version info
    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"IcongerTestWindow";
    RegisterClassW(&wc);
    HWND hidden = CreateWindowExW(0, wc.lpszClassName, L"x", WS_OVERLAPPEDWINDOW, 0, 0, 10, 10,
                                  nullptr, nullptr, wc.hInstance, nullptr);
    if (hidden) { // (no window without a desktop, e.g. some headless runners)
        // the taskbar identity round-trips, and an empty field removes the property
        WindowIconKeeper::Identity before, id, back;
        if (!RunningOnWine() && WindowIconKeeper::ReadIdentity(hidden, before)) {
            CHECK(before.id.empty());
            id.id = WindowIconKeeper::AppIdFor(L"C:\\a\\App.exe", L"C:\\i\\x.ico");
            CHECK(id.id == WindowIconKeeper::AppIdFor(L"c:\\A\\app.EXE", L"C:\\I\\X.ICO")); // case-insensitive
            CHECK(id.id != WindowIconKeeper::AppIdFor(L"C:\\a\\App.exe", L"C:\\i\\y.ico"));
            CHECK(id.id.size() < 128); // AppUserModelID limit
            id.icon = L"C:\\i\\x.ico,0";
            id.command = L"\"C:\\a\\App.exe\"";
            id.name = L"App";
            CHECK(WindowIconKeeper::WriteIdentity(hidden, id));
            CHECK(WindowIconKeeper::ReadIdentity(hidden, back));
            CHECK(back.id == id.id && back.icon == id.icon && back.command == id.command && back.name == id.name);
            CHECK(WindowIconKeeper::WriteIdentity(hidden, before));
            CHECK(WindowIconKeeper::ReadIdentity(hidden, back) && back.id.empty() && back.icon.empty());
        }
        CHECK(!HasTaskbarButton(hidden));
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        CHECK(_wcsicmp(WindowExePath(hidden).c_str(), self) == 0);
        CHECK(!WindowIsPackaged(hidden));

        // a pinned app's window gets the pin's icon but keeps its own app identity (so it stays
        // grouped with the pin), and gets its own icon back once the pin leaves the list
        ShowWindow(hidden, SW_SHOWMINNOACTIVE);
        if (!RunningOnWine() && HasTaskbarButton(hidden)) {
            Image px;
            px.w = px.h = 32;
            px.rgba.assign(32 * 32 * 4, 200);
            const std::wstring ico = g_tmp + L"\\pinned.ico";
            CHECK(WriteIco(ico, { px }));
            HICON own = (HICON)SendMessageW(hidden, WM_GETICON, ICON_BIG, 0);
            WindowIconKeeper keeper;
            keeper.Start(nullptr);
            keeper.SetPinnedIcons({ { WindowIconRules::Key(self), ico } });
            HICON set = (HICON)SendMessageW(hidden, WM_GETICON, ICON_BIG, 0);
            CHECK(set != nullptr && set != own);
            WindowIconKeeper::Identity id;
            CHECK(WindowIconKeeper::ReadIdentity(hidden, id) && id.id.empty());
            keeper.SetPinnedIcons({});
            CHECK((HICON)SendMessageW(hidden, WM_GETICON, ICON_BIG, 0) == own);
            keeper.Stop();
        }
        DestroyWindow(hidden);
    }
    CHECK(!ExeDisplayName(ExpandEnv(L"%SystemRoot%\\System32\\notepad.exe")).empty());
    // packaged apps (Windows Terminal, ...) are never offered: their taskbar identity is the package's
    for (const RunningApp& a : EnumerateTaskbarApps())
        CHECK(!a.exe.empty() && !a.windows.empty() && !WindowIsPackaged(a.windows[0]) &&
              a.exe.find(L"\\WindowsApps\\") == std::wstring::npos);
}

static void TestSetupFile()
{
    // base64 round-trips every byte value and length
    for (size_t n : { 0, 1, 2, 3, 4, 255, 256, 1000 }) {
        std::vector<uint8_t> data(n), back;
        for (size_t i = 0; i < n; ++i) data[i] = (uint8_t)(i * 7 + 3);
        CHECK(Base64Decode(Base64Encode(data), back) && back == data);
    }
    CHECK(Base64Encode({ 'M', 'a', 'n' }) == "TWFu");

    // an icon inside a DLL becomes a complete .ico
    std::vector<uint8_t> ico;
    CHECK(IcoFileBytes(ExpandEnv(L"%SystemRoot%\\System32\\shell32.dll"), 3, ico));
    CHECK(ico.size() > 22 && ico[2] == 1 && ico[4] == 7); // type icon, 7 sizes

    SetupItem pin;
    pin.name = L"Fïrefox";
    pin.shortcut = L"Firefox.lnk";
    pin.program = L"firefox.exe";
    pin.ico = ico;
    SetupItem run;
    run.name = L"Discord";
    run.program = L"discord.exe";
    run.programPath = L"C:\\Users\\x\\AppData\\Local\\Discord\\app-1\\Discord.exe";
    run.unpinned = true;
    run.ico = ico;
    std::vector<SetupItem> back;
    std::string err;
    CHECK(ParseSetup(SerializeSetup({ pin, run }, "0.9.0"), back, err));
    CHECK(back.size() == 2);
    CHECK(back.size() == 2 && back[0].name == pin.name && back[0].shortcut == pin.shortcut && !back[0].unpinned &&
          back[0].ico == ico);
    CHECK(back.size() == 2 && back[1].unpinned && back[1].programPath == run.programPath);

    CHECK(!ParseSetup("{\"hello\":1}", back, err) && !err.empty());
    CHECK(!ParseSetup("{\"iconger\":99,\"apps\":[]}", back, err)); // from a newer, incompatible Iconger
    // a damaged icon is skipped, not imported
    CHECK(ParseSetup("{\"iconger\":1,\"apps\":[{\"name\":\"x\",\"ico\":\"AAAA\"}]}", back, err) && back.empty());
}

static void TestBrandTileShapes()
{
    const std::string glyph = R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><rect x="6" y="6" width="12" height="12"/></svg>)";
    auto px = [](const Image& img, int x, int y) { return &img.rgba[((size_t)y * img.w + x) * 4]; };
    Image sq = MakeBrandTile(glyph, 0x1E40AF, 64, TileShape::RoundedSquare);
    Image ci = MakeBrandTile(glyph, 0x1E40AF, 64, TileShape::Circle);
    Image no = MakeBrandTile(glyph, 0x1E40AF, 64, TileShape::None);
    CHECK(sq.w == 64 && ci.w == 64 && no.w == 64);
    // a square tile covers near its corner, a circle doesn't; neither covers the very edge
    CHECK(px(sq, 10, 10)[3] > 200 && px(ci, 10, 10)[3] < 30);
    CHECK(px(sq, 0, 0)[3] == 0 && px(ci, 0, 0)[3] == 0);
    // on a dark tile the glyph is white; without a tile the glyph itself is the colour
    CHECK(px(sq, 32, 32)[0] > 230 && px(sq, 32, 32)[1] > 230);
    CHECK(px(no, 32, 32)[3] > 200 && px(no, 32, 32)[0] == 0x1E && px(no, 32, 32)[2] == 0xAF);
    CHECK(px(no, 8, 32)[3] < 30); // and nothing around it
    // lunasvg follows gradients that inherit their stops from another gradient
    const std::string grad = R"svg(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 10 10">
        <defs><linearGradient id="a"><stop offset="0" stop-color="#0000ff"/><stop offset="1" stop-color="#0000ff"/></linearGradient>
        <linearGradient id="b" xlink:href="#a"/></defs><rect width="10" height="10" fill="url(#b)"/></svg>)svg";
    Image g;
    CHECK(RenderSvg(grad, 16, g) && px(g, 8, 8)[2] > 200 && px(g, 8, 8)[3] > 200);
}

static void TestUnusedIcons()
{
    std::wstring dir = g_tmp + L"\\unused";
    CreateDirectoryW(dir.c_str(), nullptr);
    Image px;
    px.w = px.h = 16;
    px.rgba.assign(16 * 16 * 4, 255);
    for (const wchar_t* n : { L"\\Used.ico", L"\\spare.ico" }) CHECK(WriteIco(dir + n, { px }));
    std::vector<std::wstring> unused = UnusedIconFiles(dir, { dir + L"\\USED.ICO", L"C:\\elsewhere.ico" });
    CHECK(unused.size() == 1 && unused[0] == dir + L"\\spare.ico");
    CHECK(UnusedIconFiles(dir + L"\\missing", {}).empty());
}

// The Start button gets a colour matrix instead of ApplyAdjust: no change must stay no change,
// and brightness / contrast must look the same as on the other icons.
static void TestStartColorMatrix()
{
    const ColorMatrix id = AdjustColorMatrix(IconAdjust());
    for (int i = 0; i < 20; ++i) CHECK(id[i] == ((i < 16 && i % 5 == 0) ? 1.0f : 0.0f));

    Image a;
    a.w = a.h = 4;
    for (int i = 0; i < 16; ++i) a.rgba.insert(a.rgba.end(), { (uint8_t)(i * 16), (uint8_t)(255 - i * 12), (uint8_t)(i * 7), 255 });
    Image b = a;
    IconAdjust adj;
    adj.brightness = 30;
    adj.contrast = 80;
    ApplyAdjust(a, adj);
    ApplyColorMatrix(b, AdjustColorMatrix(adj));
    bool same = true;
    for (size_t i = 0; i < a.rgba.size(); ++i) same &= std::abs(a.rgba[i] - b.rgba[i]) <= 1;
    CHECK(same);

    adj = IconAdjust();
    adj.hue = 120; // red goes green, as with the other icons
    Image red;
    red.w = red.h = 1;
    red.rgba = { 255, 0, 0, 255 };
    ApplyColorMatrix(red, AdjustColorMatrix(adj));
    CHECK(red.rgba[1] > red.rgba[0] && red.rgba[1] > red.rgba[2]);

    // the accent tint pulls a grey towards the accent (Windows' blue, 0xAABBGGRR) and keeps its alpha
    Image grey;
    grey.w = grey.h = 1;
    grey.rgba = { 128, 128, 128, 200 };
    ApplyColorMatrix(grey, AccentTintMatrix(0xFFD77800, 70));
    CHECK(grey.rgba[2] > grey.rgba[1] && grey.rgba[1] > grey.rgba[0] && grey.rgba[3] == 200);

    // apps are matched to the taskbar buttons the helper saw, by the start of the button's name
    const std::string buttons = "308046B0AF4A39CB\tFirefox - 1 running window pinned\n"
                                "md.obsidian\tObsidian (2) pinned\r\n"
                                "Code.Insiders\tVisual Studio Code - Insiders pinned\n"
                                "Microsoft.Windows.Explorer\tFile Explorer pinned\n";
    CHECK(MatchTaskbarButton(buttons, L"Firefox") == L"308046B0AF4A39CB");
    CHECK(MatchTaskbarButton(buttons, L"obsidian") == L"md.obsidian");
    CHECK(MatchTaskbarButton(buttons, L"File Explorer") == L"Microsoft.Windows.Explorer");
    CHECK(MatchTaskbarButton(buttons, L"Visual Studio") == L"Code.Insiders"); // loose: nothing better
    CHECK(MatchTaskbarButton(buttons, L"Fire").empty());
    CHECK(MatchTaskbarButton(buttons, L"Zed").empty());
}

int wmain()
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_tmp = std::wstring(tmp) + L"iconger-tests-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(g_tmp.c_str(), nullptr);
    SetDataDirForTests(g_tmp + L"\\data");

    TestExtractSystemIcon();
    TestSquareResize();
    TestImportPngUnicodePath();
    TestShortcutIconRoundTrip();
    TestLeftoverDetection();
    TestPackagedApps();
    TestAdjust();
    TestStartColorMatrix();
    TestIconLibraries();
    TestIconLibrariesOnline();
    TestBackup();
    TestThemeSetting();
    TestUpdater();
    TestWindowIcons();
    TestSetupFile();
    TestBrandTileShapes();
    TestUnusedIcons();

    // best-effort cleanup
    SHFILEOPSTRUCTW op = {};
    std::wstring from = g_tmp + L'\0';
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NO_UI;
    SHFileOperationW(&op);

    CoUninitialize();
    std::printf(g_failures ? "%d check(s) failed\n" : "all tests passed\n", g_failures);
    return g_failures ? 1 : 0;
}
