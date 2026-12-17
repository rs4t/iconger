// "Settings" page: grouped rows, like Windows 11 settings.
#include "app_internal.h"
#include <optional>

using namespace appui;
using Microsoft::WRL::ComPtr;

// ============================================================================
// Settings page
// ============================================================================

namespace {

// Small label above a group; the experimental one gets a purple dot.
void GroupLabel(const char* label, bool experimental = false)
{
    ImGui::Dummy(ImVec2(0, S(6)));
    ImGui::PushFont(fonts.semibold, fontSmall);
    if (experimental) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + S(4), p.y + ImGui::GetFontSize() * 0.5f + S(1)), S(4), violet);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(14));
    }
    ImGui::PushStyleColor(ImGuiCol_Text, experimental ? violet : textSecondary);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(4));
}

void BeginGroupCard(const char* id, float width, bool experimental = false)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, card);
    ImGui::PushStyleColor(ImGuiCol_Border, experimental ? FadeCol(violet, 0.35f) : border);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(20), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(8), 0));
    ImGui::BeginChild(id, ImVec2(width, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding |
                      ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void EndGroupCard() { ImGui::EndChild(); }

// One row: title (+ description) on the left, a control of `controlW` x `controlH` on the
// right, centred. `control` draws it; the cursor is already in place. Rows after the first
// get a hairline above them.
void Row(bool first, const char* title, const char* desc, float controlW, float controlH,
         const std::function<void()>& control)
{
    const float w = ImGui::GetContentRegionAvail().x;
    ImVec2 start = ImGui::GetCursorPos();
    if (!first) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + w, p.y), border, S(1));
    }
    const float minH = S(64);
    ImGui::PushID(title);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(8), S(2)));
    ImGui::PushTextWrapPos(start.x + w - controlW - S(24));
    ImGui::SetCursorPos(ImVec2(start.x, start.y + (desc ? S(13) : (minH - ImGui::GetFontSize()) * 0.5f)));
    ImGui::PushFont(fonts.semibold, 0);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    if (desc) {
        ImGui::PushFont(nullptr, fontSmall);
        ImGui::PushStyleColor(ImGuiCol_Text, textSecondary);
        ImGui::TextWrapped("%s", desc);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    ImGui::PopTextWrapPos();
    ImGui::PopStyleVar();
    const float h = std::max(minH, ImGui::GetCursorPosY() - start.y + S(11));
    if (control) {
        ImGui::SetCursorPos(ImVec2(start.x + w - controlW, start.y + (h - controlH) * 0.5f));
        control();
    }
    ImGui::SetCursorPos(ImVec2(start.x, start.y + h));
    ImGui::Dummy(ImVec2(0, 0)); // SetCursorPos alone doesn't extend the parent's bounds
    ImGui::PopID();
}

} // namespace

void App::DrawThemePicker(float segW)
{
    const char* names[] = { "System", "Light", "Dark" };
    const wchar_t* values[] = { L"system", L"light", L"dark" };
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + segW, p.y + S(34)), bg, S(9));
    int cur = 0;
    for (int i = 0; i < 3; ++i) if (m_settings.theme == values[i]) cur = i;
    const float cw = (segW - S(6)) / 3;
    const float hx = anim::Smooth("##themehl", (float)cur, 18.0f);
    dl->AddRectFilled(ImVec2(p.x + S(3) + cw * hx, p.y + S(3)), ImVec2(p.x + S(3) + cw * (hx + 1), p.y + S(31)), accentBg, S(7));
    for (int i = 0; i < 3; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(p.x + S(3) + cw * i, p.y + S(3)));
        if (ui::Button(names[i], nullptr, i == cur ? ui::ButtonKind::Selected : ui::ButtonKind::Ghost, ImVec2(cw, S(28))) &&
            i != cur) {
            m_settings.theme = values[i];
            m_settings.Save();
            ApplyTheme();
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + S(34)));
    ImGui::Dummy(ImVec2(segW, 0));
}

void App::DrawSettingsPage()
{
    {
        anim::Rise rise(0);
        ImGui::PushFont(fonts.bold, fontH1);
        ImGui::TextUnformatted("Settings");
        ImGui::PopFont();
    }

    ImGui::BeginChild("##settings", ImVec2(0, 0), 0, ImGuiWindowFlags_NoBackground);
    const float maxW = std::min(ImGui::GetContentRegionAvail().x, S(760));
    const float toggleW = S(40), toggleH = S(22), btnH = ImGui::GetFrameHeight();
    std::optional<anim::Rise> group; // the groups rise in one after another
    int n = 1;
    bool save = false;

    // ---- Appearance ----
    group.emplace(n++, 18.0f);
    GroupLabel("Appearance");
    BeginGroupCard("##appearance", maxW);
    {
        const float segW = S(222);
        Row(true, "Theme", "Follows Windows unless you pick one.", segW, S(34), [&] { DrawThemePicker(segW); });
    }
    EndGroupCard();
    group.reset();

    // ---- Icons ----
    group.emplace(n++, 18.0f);
    GroupLabel("Icons");
    BeginGroupCard("##icons", maxW);
    Row(true, "Search online icon libraries", "About 20,000 app icons in many styles. Turn off to keep Iconger fully offline.",
        toggleW, toggleH, [&] {
            if (ui::Toggle("##online", &m_settings.onlineLibraries)) {
                m_settings.Save();
                if (m_settings.onlineLibraries) { m_library.EnsureIndex(); if (m_editing >= 0) SearchLibraries(); }
            }
        });
    {
        const float comboW = S(190);
        Row(false, "Icon style", "Keep library results to one style, or show all of them.", comboW, btnH, [&] {
            const int current = LibraryFromName(U8(m_settings.iconStyle));
            ImGui::SetNextItemWidth(comboW);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, bg);
            ImGui::PushStyleColor(ImGuiCol_PopupBg, card);
            ImGui::PushStyleColor(ImGuiCol_Button, bg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accentBg);
            if (ImGui::BeginCombo("##style", current < 0 ? "All styles" : LibraryName((IconLibrary)current))) {
                for (int lib = -1; lib < (int)IconLibrary::Count; ++lib)
                    if (ImGui::Selectable(lib < 0 ? "All styles" : LibraryName((IconLibrary)lib), lib == current) && lib != current) {
                        if (m_editing >= 0) SetIconStyle(lib);
                        else { m_settings.iconStyle = lib < 0 ? L"" : Utf8ToWide(LibraryName((IconLibrary)lib)); m_settings.Save(); }
                    }
                ImGui::EndCombo();
            }
            ImGui::PopStyleColor(4);
        });
    }
    Row(false, "Downloaded icons", "Library icons you looked at are kept on this PC. Icons you applied always stay.",
        S(100), btnH, [&] {
            if (ui::Button("Clear", ICON_TRASH, ui::ButtonKind::Secondary, ImVec2(S(100), 0))) {
                // only the download cache; applied icons live in the icons folder and stay put
                std::wstring dir = DataDir() + L"\\cache";
                WIN32_FIND_DATAW ffd = {};
                // *.bin* also catches temp files an interrupted download left behind (x.bin.tmp123)
                HANDLE h = FindFirstFileW((dir + L"\\*.bin*").c_str(), &ffd);
                int cleared = 0;
                if (h != INVALID_HANDLE_VALUE) {
                    do { if (DeleteFileW((dir + L"\\" + ffd.cFileName).c_str())) ++cleared; } while (FindNextFileW(h, &ffd));
                    FindClose(h);
                }
                m_library.Reset();
                if (m_settings.onlineLibraries && m_editing >= 0) { m_library.EnsureIndex(); SearchLibraries(); }
                ui::Toast(ui::ToastKind::Success, "Cleared " + std::to_string(cleared) + " downloaded file(s).");
            }
        });
    EndGroupCard();
    group.reset();

    // ---- Taskbar ----
    group.emplace(n++, 18.0f);
    GroupLabel("Taskbar");
    BeginGroupCard("##taskbar", maxW);
    {
        bool on = m_settings.unpinnedIcons;
        Row(true, "Custom icons for apps that aren't pinned",
            "Iconger puts the icon back each time the app opens, so it keeps running in the background "
            "(closing its window hides it). Some apps may flash their own icon for a moment.",
            toggleW, toggleH, [&] { if (ui::Toggle("##unpinned", &on)) SetUnpinnedIcons(on); });
    }
    if (StartButtonSupported()) {
        bool on = HasAccentTint();
        Row(false, "Tint the taskbar with your accent colour",
            "Taskbar icons take on Windows' accent colour and follow it when it changes (with your wallpaper, "
            "if Windows picks the accent colour automatically). Choose the apps and the strength on the Pinned apps "
            "page. Iconger keeps running in the background.",
            toggleW, toggleH, [&] { if (ui::Toggle("##accent", &on)) SetAccentTint(on); });
    }
    if (m_settings.unpinnedIcons || m_settings.windowIcons) {
        bool startup = m_startsWithWindows;
        Row(false, "Start with Windows", "Starts Iconger in the background when you sign in, so these icons are back after a restart.",
            toggleW, toggleH, [&] {
                if (ui::Toggle("##startup", &startup)) {
                    if (!SetStartWithWindows(startup, ExePath())) ui::Toast(ui::ToastKind::Error, "Couldn't change the startup setting.");
                    m_startsWithWindows = StartsWithWindows();
                }
            });
        if (!m_keeper.Blocked().empty()) {
            std::string names;
            for (const auto& exe : m_keeper.Blocked()) names += (names.empty() ? "" : ", ") + U8(ExeDisplayName(exe));
            ImGui::PushTextWrapPos(0);
            ImGui::PushStyleColor(ImGuiCol_Text, warning);
            ImGui::TextWrapped(ICON_ALERT "  Windows didn't let Iconger change: %s (running as administrator).", names.c_str());
            ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
            ImGui::Dummy(ImVec2(0, S(12)));
        }
    }
    EndGroupCard();
    group.reset();

    // ---- Experimental ----
    group.emplace(n++, 18.0f);
    GroupLabel("Experimental", true);
    BeginGroupCard("##experimental", maxW, true);
    {
        bool on = m_settings.windowIcons;
        Row(true, "Custom icons on open windows too",
            "Pinned apps show their new icon on their windows as well: in the title bar, in Alt+Tab, and on "
            "taskbar buttons that aren't combined (\"Never combine\", or taskbar mods). Iconger keeps running in the background.",
            toggleW, toggleH, [&] { if (ui::Toggle("##windowicons", &on)) SetWindowIcons(on); });
    }
    EndGroupCard();
    group.reset();

    // ---- Startup and updates ----
    group.emplace(n++, 18.0f);
    GroupLabel("Startup and updates");
    BeginGroupCard("##updates", maxW);
    Row(true, "Show Iconger in the Start menu", "So Windows search finds it, and you can pin it from there.", toggleW, toggleH, [&] {
        if (ui::Toggle("##startmenu", &m_settings.startMenuShortcut)) {
            m_settings.Save();
            if (m_settings.startMenuShortcut) {
                if (!EnsureStartMenuShortcut(ExePath())) ui::Toast(ui::ToastKind::Error, "Couldn't add Iconger to the Start menu.");
            } else {
                RemoveStartMenuShortcut();
            }
        }
    });
    Row(false, "Check for updates at startup", "Each time Iconger opens, it asks GitHub whether there's a newer version.",
        toggleW, toggleH, [&] { save |= ui::Toggle("##checkupdates", &m_settings.checkUpdates); });
    {
        const char* status = m_update == UpdateState::Checking ? "Checking..." : m_update == UpdateState::UpToDate ? "Up to date."
                           : m_update == UpdateState::Available ? "A new version is out." : m_update == UpdateState::Failed
                           ? "Couldn't reach GitHub." : nullptr;
        const float bw = S(150);
        Row(false, "Iconger " ICONGER_VERSION, status, bw, btnH, [&] {
            const bool busy = m_update == UpdateState::Checking || m_update == UpdateState::Installing;
            if (m_update == UpdateState::Available) {
                std::string label = "Update to v" + m_release.version;
                if (ui::Button(label.c_str(), ICON_DOWNLOAD, ui::ButtonKind::Primary, ImVec2(bw, 0))) m_openUpdate = true;
            } else if (ui::Button("Check now", ICON_REFRESH, ui::ButtonKind::Secondary, ImVec2(bw, 0), !busy)) {
                StartUpdateCheck(true);
            }
        });
    }
    EndGroupCard();
    group.reset();

    // ---- a fallback: icons normally apply instantly, so this sits below the everyday settings ----
    group.emplace(n++, 18.0f);
    GroupLabel("Icon not updating?");
    BeginGroupCard("##apply", maxW);
    Row(true, "Restart Explorer", "New icons normally show up right away. If one gets stuck, this makes Windows reload every icon.",
        S(150), btnH, [&] {
            if (ui::Button(m_restarting ? "Restarting..." : "Restart", ICON_REFRESH, ui::ButtonKind::Secondary,
                           ImVec2(S(150), 0), !m_restarting))
                RequestRestart();
        });
    Row(false, "Ask before restarting Explorer", "The taskbar and desktop blink for a second while it restarts.",
        toggleW, toggleH, [&] { save |= ui::Toggle("##confirm", &m_settings.confirmRestart); });
    Row(false, "Clear the icon cache on restart", "Deletes Windows' icon cache files during the restart. Fixes icons that stay old.",
        toggleW, toggleH, [&] { save |= ui::Toggle("##iconcache", &m_settings.clearIconCache); });
    EndGroupCard();
    group.reset();

    // ---- Your setup ----
    group.emplace(n++, 18.0f);
    GroupLabel("Your setup");
    BeginGroupCard("##setup", maxW);
    {
        const float bw = S(110);
        Row(true, "Back up or move your icons", "One file with every custom icon and the app it belongs to. Import it later, or on another PC.",
            bw * 2 + S(8), btnH, [&] {
                if (ui::Button("Import", ICON_DOWNLOAD, ui::ButtonKind::Secondary, ImVec2(bw, 0))) ImportSetup();
                ui::Tooltip("Apply the icons from a .iconger file. Originals are backed up first, as usual.");
                ImGui::SameLine(0, S(8));
                if (ui::Button("Export", ICON_UPLOAD, ui::ButtonKind::Secondary, ImVec2(bw, 0))) ExportSetup();
                ui::Tooltip("Save your icons to a .iconger file");
            });
        const std::wstring icons = IconsDir(), pins = GetPinnedShortcutsFolder();
        const std::string iconsU8 = U8(icons), pinsU8 = U8(pins);
        Row(false, "Converted icons", iconsU8.c_str(), S(100), btnH, [&] {
            if (ui::Button("Open", ICON_EXTERNAL, ui::ButtonKind::Secondary, ImVec2(S(100), 0))) OpenPath(icons);
        });
        Row(false, "Pinned shortcuts", pinsU8.c_str(), S(100), btnH, [&] {
            if (ui::Button("Open", ICON_EXTERNAL, ui::ButtonKind::Secondary, ImVec2(S(100), 0))) OpenPath(pins);
        });
    }
    EndGroupCard();
    group.reset();
    if (save) m_settings.Save();

    // ---- Help ----
    group.emplace(n++, 18.0f);
    GroupLabel("Help");
    BeginGroupCard("##help", maxW);
    Row(true, "Take the tour again", "The welcome screen and a short tour of the app. Your icons and settings stay as they are.",
        S(150), btnH, [&] {
            if (ui::Button("Start the tour", ICON_SPARKLES, ui::ButtonKind::Secondary, ImVec2(S(150), 0))) {
                CloseEditor();
                m_page = Page::Pinned;
                m_replayWelcome = true;
            }
        });
    EndGroupCard();
    group.reset();

    // ---- footer ----
    group.emplace(n++, 18.0f);
    ImGui::Dummy(ImVec2(0, S(8)));
    ImGui::PushFont(nullptr, fontSmall);
    float fy = ImGui::GetCursorPosY(), fx = ImGui::GetCursorPosX();
    ImGui::PushStyleColor(ImGuiCol_TextLink, textSecondary);
    if (ImGui::TextLink("GitHub")) ShellExecuteA(nullptr, "open", kRepoUrl, nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::PopStyleColor();
    ImGui::SameLine(0, S(14));
    ImGui::PushStyleColor(ImGuiCol_Text, textMuted);
    ImGui::TextUnformatted("F5 reload  \xC2\xB7  Ctrl+O browse  \xC2\xB7  Ctrl+S apply  \xC2\xB7  Esc close");
    ImGui::PopStyleColor();
    if (m_settings.unpinnedIcons || m_settings.windowIcons) {
        const char* quit = "Quit Iconger completely";
        ImGui::SameLine(fx + maxW - ImGui::CalcTextSize(quit).x);
        ImGui::SetCursorPosY(fy);
        ImGui::PushStyleColor(ImGuiCol_TextLink, danger);
        if (ImGui::TextLink(quit)) m_quit = true; // custom icons of unpinned apps go back to normal until Iconger runs again
        ImGui::PopStyleColor();
        ui::Tooltip("Stops Iconger, including in the background. Open windows get their own icons back "
                    "until Iconger runs again.");
    }
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, S(12)));
    group.reset();
    ImGui::EndChild();
}
