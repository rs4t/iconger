#include "ui/theme.h"
#include "app_paths.h"
#include <windows.h>
#include <initializer_list>

namespace theme {

Fonts fonts;
static float g_scale = 1.0f;
static bool g_dark = true;

float Scale() { return g_scale; }

static constexpr ImU32 Hex(unsigned rgb, unsigned a = 255)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a);
}

void SetDark(bool dark)
{
    g_dark = dark;
    if (dark) {
        bg = panel    = Hex(0x15151E);
        card          = Hex(0x1D1D28);
        cardHover     = Hex(0x262633);
        accentBg      = Hex(0x262633);
        border        = Hex(0x2E2E3D);
        borderStrong  = Hex(0x3C3C50);
        logoSlot      = Hex(0x4A4A60);
        taskbarBg     = Hex(0x1A1A24);
        primary       = Hex(0xF08A4B);
        primaryHover  = Hex(0xF5A06A);
        primarySoft   = Hex(0xF08A4B, 36);
        onPrimary     = Hex(0x1A1006);
        success       = Hex(0x4CC38A);
        successSoft   = Hex(0x4CC38A, 34);
        warning       = Hex(0xF5C451);
        warningSoft   = Hex(0xF5C451, 28);
        warningBorder = Hex(0xF5C451, 70);
        danger        = Hex(0xEF5A5A);
        dangerSoft    = Hex(0xEF5A5A, 32);
        violet        = Hex(0x9C9CF7);
        violetSoft    = Hex(0x9C9CF7, 36);
        text          = Hex(0xECECF3);
        textDim       = Hex(0xCDCDD9);
        textSecondary = Hex(0xA3A3B8);
        textMuted     = Hex(0x6E6E85);
        overlay       = Hex(0xFFFFFF);
        knobFill      = Hex(0xF4F4F8);
    } else {
        bg = panel    = Hex(0xF4F4F8);
        card          = Hex(0xFFFFFF);
        cardHover     = Hex(0xF0F0F5);
        accentBg      = Hex(0xE8E8F0);
        border        = Hex(0xD6D6E2);
        borderStrong  = Hex(0xBDBDCE);
        logoSlot      = Hex(0xA3A3B8);
        taskbarBg     = Hex(0xEDEDF3);
        primary       = Hex(0xB4501A);
        primaryHover  = Hex(0x9C4414);
        primarySoft   = Hex(0xB4501A, 30);
        onPrimary     = Hex(0xFFFFFF);
        success       = Hex(0x15803D);
        successSoft   = Hex(0x15803D, 26);
        warning       = Hex(0xA16207);
        warningSoft   = Hex(0xCA8A04, 30);
        warningBorder = Hex(0xCA8A04, 90);
        danger        = Hex(0xDC2626);
        dangerSoft    = Hex(0xDC2626, 22);
        violet        = Hex(0x5B5BD6);
        violetSoft    = Hex(0x5B5BD6, 28);
        text          = Hex(0x15151E);
        textDim       = Hex(0x2E2E3D);
        textSecondary = Hex(0x4A4A5E);
        textMuted     = Hex(0x6E6E85);
        overlay       = Hex(0x000000);
        knobFill      = Hex(0xFFFFFF);
    }
}

bool IsDark() { return g_dark; }

bool SystemUsesDarkTheme()
{
    DWORD light = 0, size = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) != ERROR_SUCCESS)
        return true; // older Windows: Iconger has always been dark
    return light == 0;
}

bool ResolveDark(const std::wstring& setting)
{
    if (setting == L"light") return false;
    if (setting == L"dark") return true;
    return SystemUsesDarkTheme();
}

static unsigned long ColorRef(ImU32 c) { return c & 0x00FFFFFF; } // IM_COL32 is 0xAABBGGRR, like COLORREF
unsigned long BgColorRef() { return ColorRef(bg); }
unsigned long BorderColorRef() { return ColorRef(border); }

static ImVec4 V(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

static void MergeIcons(ImFontAtlas* atlas)
{
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(1001), RT_RCDATA);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    void* data = mem ? LockResource(mem) : nullptr;
    if (!data) return;
    ImFontConfig cfg;
    cfg.MergeMode = true;
    cfg.FontDataOwnedByAtlas = false; // resource memory lives as long as the exe
    cfg.GlyphOffset = ImVec2(0, 2.0f);
    cfg.GlyphMinAdvanceX = fontBody;
    atlas->AddFontFromMemoryTTF(data, (int)SizeofResource(nullptr, res), fontBody, &cfg);
}

// Pinned app names can be Chinese/Japanese; Segoe UI has no glyphs for them.
// The 1.92 atlas only rasterizes glyphs that are actually drawn.
// The file is ~20 MB, so it's read once, shared between faces, and let go with the fonts.
static std::vector<uint8_t> g_cjk;

static void MergeCjkFallback(ImFontAtlas* atlas)
{
    std::vector<uint8_t>& data = g_cjk;
    if (data.empty() && !ReadWholeFile(ExpandEnv(L"%SystemRoot%\\Fonts\\msyh.ttc"), data)) return;
    if (data.empty()) return;
    ImFontConfig cfg;
    cfg.MergeMode = true;
    cfg.FontDataOwnedByAtlas = false;
    atlas->AddFontFromMemoryTTF(data.data(), (int)data.size(), fontBody, &cfg);
}

// Geist from the exe's resources, then the first system font that exists as a fallback for
// scripts Geist doesn't cover (or as the face itself if the resource is missing), then
// Lucide, then CJK. Merged sources only fill glyphs the earlier ones lack.
static ImFont* AddFace(ImFontAtlas* atlas, int geistRes, std::initializer_list<const wchar_t*> files, bool withCjk)
{
    ImFont* f = nullptr;
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(geistRes), RT_RCDATA);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    if (void* data = mem ? LockResource(mem) : nullptr) {
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false; // resource memory lives as long as the exe
        f = atlas->AddFontFromMemoryTTF(data, (int)SizeofResource(nullptr, res), fontBody, &cfg);
    }
    for (const wchar_t* file : files) {
        std::wstring path = ExpandEnv(std::wstring(L"%SystemRoot%\\Fonts\\") + file);
        if (!FileExists(path)) continue;
        ImFontConfig cfg;
        cfg.MergeMode = f != nullptr;
        ImFont* sys = atlas->AddFontFromFileTTF(WideToUtf8(path).c_str(), fontBody, &cfg);
        if (!f) f = sys;
        if (sys) break;
    }
    if (!f) {
        // Give the built-in font an explicit size too: merging the (explicitly sized)
        // icon font into a font with an implicit size is not allowed.
        ImFontConfig cfg;
        cfg.SizePixels = fontBody;
        f = atlas->AddFontDefault(&cfg);
    }
    MergeIcons(atlas);
    if (withCjk) MergeCjkFallback(atlas);
    return f;
}

void LoadFonts()
{
    // Segoe UI ships with every Windows 10/11; the others cover stripped-down installs.
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    fonts.regular  = AddFace(atlas, 1003, { L"segoeui.ttf", L"arial.ttf", L"tahoma.ttf" }, true);
    fonts.semibold = AddFace(atlas, 1004, { L"seguisb.ttf", L"arialbd.ttf", L"tahomabd.ttf" }, true);
    fonts.bold     = AddFace(atlas, 1005, { L"segoeuib.ttf", L"arialbd.ttf", L"tahomabd.ttf" }, false);
    ImGui::GetIO().FontDefault = fonts.regular;
}

void UnloadFonts()
{
    fonts = {};
    std::vector<uint8_t>().swap(g_cjk);
}

void ApplyStyle(float dpiScale)
{
    g_scale = dpiScale;
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();

    s.WindowPadding     = ImVec2(0, 0);
    s.WindowRounding    = 0;
    s.WindowBorderSize  = 0;
    s.ChildRounding     = 12;
    s.ChildBorderSize   = 1;
    s.FramePadding      = ImVec2(12, 8);
    s.FrameRounding     = 8;
    s.FrameBorderSize   = 1;
    s.ItemSpacing       = ImVec2(10, 10);
    s.ItemInnerSpacing  = ImVec2(8, 6);
    s.ScrollbarSize     = 10;
    s.ScrollbarRounding = 6;
    s.GrabRounding      = 6;
    s.PopupRounding     = 12;
    s.PopupBorderSize   = 1;
    s.WindowTitleAlign  = ImVec2(0.5f, 0.5f);
    s.ButtonTextAlign   = ImVec2(0.5f, 0.5f);
    s.FontSizeBase      = fontBody;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = V(text);
    c[ImGuiCol_TextDisabled]         = V(textMuted);
    c[ImGuiCol_WindowBg]             = V(bg);
    c[ImGuiCol_ChildBg]              = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg]              = V(card);
    c[ImGuiCol_Border]               = V(border);
    c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]              = V(bg);
    c[ImGuiCol_FrameBgHovered]       = V(card);
    c[ImGuiCol_FrameBgActive]        = V(card);
    c[ImGuiCol_Button]               = V(card);
    c[ImGuiCol_ButtonHovered]        = V(accentBg);
    c[ImGuiCol_ButtonActive]         = V(borderStrong);
    c[ImGuiCol_Header]               = V(accentBg);
    c[ImGuiCol_HeaderHovered]        = V(accentBg);
    c[ImGuiCol_HeaderActive]         = V(borderStrong);
    c[ImGuiCol_CheckMark]            = V(primary);
    c[ImGuiCol_SliderGrab]           = V(primary);
    c[ImGuiCol_SliderGrabActive]     = V(primaryHover);
    c[ImGuiCol_Separator]            = V(border);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]        = V(accentBg);
    c[ImGuiCol_ScrollbarGrabHovered] = V(borderStrong);
    c[ImGuiCol_ScrollbarGrabActive]  = V(textMuted);
    c[ImGuiCol_TextSelectedBg]       = V(primarySoft);
    c[ImGuiCol_NavCursor]            = V(primary);
    c[ImGuiCol_ModalWindowDimBg]     = g_dark ? ImVec4(0.03f, 0.03f, 0.06f, 0.70f) : ImVec4(0.08f, 0.08f, 0.12f, 0.35f);

    s.ScaleAllSizes(dpiScale);
    s.FontScaleDpi = dpiScale;
}

} // namespace theme
