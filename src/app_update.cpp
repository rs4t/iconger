// Self-update (check, install, sidebar status) and the first-run welcome screen.
#include "app_internal.h"

using namespace appui;
using Microsoft::WRL::ComPtr;

// ============================================================================
// Updates
// ============================================================================

void App::StartUpdateCheck(bool manual)
{
    if (m_update == UpdateState::Checking || m_update == UpdateState::Installing) return;
    m_update = UpdateState::Checking;
    m_updateTime = ImGui::GetTime();
    m_updateManual = manual;
    m_updateError.clear();
    m_jobs.Submit([this]() -> JobPool::Done {
        ReleaseInfo rel;
        std::string err;
        bool ok = FetchLatestRelease(rel, err);
        return [this, ok, rel, err] {
            m_updateTime = ImGui::GetTime();
            if (!ok) {
                m_update = UpdateState::Failed;
                m_updateError = err;
                if (m_updateManual) ui::Toast(ui::ToastKind::Error, "Couldn't check for updates: " + err);
            } else if (!IsNewerVersion(rel.version, ICONGER_VERSION)) {
                m_update = UpdateState::UpToDate;
                if (m_updateManual) ui::Toast(ui::ToastKind::Success, "You have the latest version (v" ICONGER_VERSION ").");
            } else {
                m_release = rel;
                m_update = UpdateState::Available;
                // a skipped version still shows in the sidebar, it just doesn't pop up by itself
                m_openUpdate = m_updateManual || Utf8ToWide(rel.version) != m_settings.skippedVersion;
            }
        };
    });
}

void App::InstallUpdate()
{
    if (m_update != UpdateState::Available) return;
    m_update = UpdateState::Installing;
    m_updateTime = ImGui::GetTime();
    m_updateError.clear();
    m_jobs.Submit([this, rel = m_release, exe = ExePath()]() -> JobPool::Done {
        std::string err;
        bool ok = DownloadAndInstallUpdate(rel, exe, err);
        return [this, ok, err] {
            m_updateTime = ImGui::GetTime();
            if (ok) {
                m_relaunch = true; // main closes the window and starts the new exe
                return;
            }
            m_update = UpdateState::Available;
            m_updateError = err;
            m_openUpdate = true;
        };
    });
}

// Small status line at the bottom of the sidebar: checking / up to date / update available.
void App::DrawUpdateStatus(float width)
{
    // "v0.12.0 · Up to date": always shown at the cursor. Click to check again, or to
    // open the update dialog when there is one.
    const bool spinning = m_update == UpdateState::Checking || m_update == UpdateState::Installing;
    if (spinning) ui::KeepAnimating(0.1f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 size(width, S(30));
    const bool clicked = ImGui::InvisibleButton("##update", size) && !spinning;
    const bool hovered = ImGui::IsItemHovered();
    const float hov = anim::Smooth(ImGui::GetItemID(), hovered && !spinning ? 1.0f : 0.0f, 16.0f);
    if (clicked) {
        if (m_update == UpdateState::Available) m_openUpdate = true;
        else StartUpdateCheck(true);
    }

    const char* icon = nullptr; // nullptr = spinner
    ImU32 iconCol = textMuted, textCol = textMuted;
    std::string label = "v" ICONGER_VERSION;
    switch (m_update) {
    case UpdateState::Checking:   label = "Checking..."; break;
    case UpdateState::Installing: label = "Updating..."; break;
    case UpdateState::UpToDate:   icon = ICON_CIRCLE_CHECK; iconCol = success; label += " · Up to date"; break;
    case UpdateState::Failed:     icon = ICON_ALERT; label += " · Offline"; break;
    case UpdateState::Available:  icon = ICON_DOWNLOAD; iconCol = primary; textCol = text; label = "Update to v" + m_release.version; break;
    default:                      icon = ICON_INFO; break;
    }
    if (hovered) {
        ui::Tooltip(m_update == UpdateState::Available ? "See what's new and update"
                    : m_update == UpdateState::Failed ? ("Couldn't reach GitHub: " + m_updateError + ". Click to try again.").c_str()
                    : "Check for updates");
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 fill = m_update == UpdateState::Available ? MixCol(primarySoft, FadeCol(primary, 0.24f), hov) : FadeCol(accentBg, hov * 0.7f);
    if (fill >> IM_COL32_A_SHIFT) dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), fill, S(8));

    ImGui::PushFont(nullptr, fontSmall);
    const float cy = p.y + size.y * 0.5f, fh = ImGui::GetFontSize();
    if (icon) {
        dl->AddText(ImVec2(p.x + S(8), cy - fh * 0.5f), iconCol, icon);
    } else {
        ImVec2 c(p.x + S(15), cy);
        float a0 = (float)ImGui::GetTime() * 6.0f;
        dl->PathArcTo(c, S(5.5f), a0, a0 + IM_PI * 1.4f, 24);
        dl->PathStroke(textSecondary, S(1.6f));
    }
    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::RenderTextEllipsis(dl, ImVec2(p.x + S(30), cy - fh * 0.5f), ImVec2(p.x + size.x - S(4), cy + fh),
                              p.x + size.x - S(4), label.c_str(), nullptr, nullptr);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// Release notes, lightly cleaned of markdown: headings, bullets, **bold** and `code` marks.
void appui::DrawReleaseNotes(const std::string& markdown)
{
    ImGui::PushTextWrapPos(0);
    size_t pos = 0;
    const std::string& n = markdown;
    while (pos < n.size()) {
        size_t eol = n.find('\n', pos);
        if (eol == std::string::npos) eol = n.size();
        std::string line = n.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.find("iconger.exe` below") != std::string::npos) continue;
        for (const char* mark : { "**", "`" })
            for (size_t m; (m = line.find(mark)) != std::string::npos;) line.erase(m, strlen(mark));
        if (line.rfind("#", 0) == 0) {
            line.erase(0, line.find_first_not_of("# "));
            ImGui::Dummy(ImVec2(0, S(2)));
            ImGui::PushFont(fonts.semibold, 0);
            ImGui::TextUnformatted(line.c_str());
            ImGui::PopFont();
        } else if (line.rfind("- ", 0) == 0 || line.rfind("* ", 0) == 0) {
            ImGui::PushStyleColor(ImGuiCol_Text, textDim);
            ImGui::Bullet();
            ImGui::SameLine();
            ImGui::TextWrapped("%s", line.c_str() + 2);
            ImGui::PopStyleColor();
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, textDim);
            ImGui::TextWrapped("%s", line.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::PopTextWrapPos();
}

// ============================================================================
// First run
// ============================================================================

void App::DrawWelcome()
{
    anim::Scene("welcome");
    ImGui::SetCursorPos(ImVec2(0, 0));
    // scrolls (wheel only, no bar) if the window is too small for it
    ImGui::BeginChild("##welcome", ImVec2(0, 0), 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    const float winW = ImGui::GetWindowWidth(), winH = ImGui::GetWindowHeight();
    const float colW = std::min(S(520), winW - S(48));
    const float x0 = (winW - colW) * 0.5f;
    const float top = std::max(S(20), (winH - m_welcomeHeight) * 0.5f);
    ImGui::SetCursorPos(ImVec2(x0, top));

    auto centered = [&](const char* s, ImU32 col) {
        ImGui::SetCursorPosX(x0 + std::max(0.0f, (colW - ImGui::CalcTextSize(s).x) * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(s);
        ImGui::PopStyleColor();
    };

    ImGui::PushTextWrapPos(x0 + colW);
    {
        // the logo pops in, overshooting a little
        const float logo = S(64);
        ImGui::SetCursorPosX(x0 + (colW - logo) * 0.5f);
        ImVec2 lp = ImGui::GetCursorScreenPos();
        anim::Block b = anim::Begin();
        ui::Logo(logo);
        float t = anim::Enter(0, 0.0f, 0.55f);
        float s = anim::Enabled() ? 0.55f + 0.45f * anim::EaseOutBack(std::min(1.0f, anim::SceneTime() / 0.55f), 2.2f) : 1.0f;
        anim::End(b, t, ImVec2(0, 0), s, ImVec2(lp.x + logo * 0.5f, lp.y + logo * 0.5f));
    }
    ImGui::Dummy(ImVec2(0, S(4)));
    {
        anim::Rise r(2);
        ImGui::PushFont(fonts.bold, 28.0f);
        centered("Welcome to Iconger", text);
        ImGui::PopFont();
    }
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(4));
    {
        anim::Rise r(3);
        centered("Give the apps on your taskbar the icons you want.", textSecondary);
    }
    ImGui::Dummy(ImVec2(0, S(12)));

    struct Step { const char* icon; ImU32 col, soft; const char* title; const char* body; };
    const Step steps[] = {
        { ICON_PIN, primary, primarySoft, "Pick an app on your taskbar",
          "Everything you've pinned shows up, Store apps included." },
        { ICON_WAND, violet, violetSoft, "Choose its new icon",
          "About 40,000 ready-made icons, the app's own alternatives, or your own pictures. Tweak the colours if you like." },
        { ICON_UNDO, success, successSoft, "Undo any time",
          "The original icon is backed up first, and the Restore page puts it back." },
    };
    int n = 5;
    for (const Step& st : steps) {
        anim::Rise r(n++);
        ImGui::SetCursorPosX(x0);
        ui::IconTile(st.icon, st.col, st.soft, S(40));
        ImGui::SameLine(0, S(14));
        ImGui::BeginGroup();
        ui::Heading(st.title, st.body, fontBody + 1);
        ImGui::EndGroup();
        ImGui::Dummy(ImVec2(0, S(4)));
    }
    ImGui::PopTextWrapPos();

    {
        anim::Rise r(n++);
        ImGui::SetCursorPosX(x0);
        ui::BeginCard("##welcomeopts", ImVec2(colW, 0), 16);
        {
            // theme: label on the left, System / Light / Dark on the right
            const float segW = S(222), y = ImGui::GetCursorPosY(), w = ImGui::GetContentRegionAvail().x;
            ImGui::SetCursorPosY(y + (S(34) - ImGui::GetFontSize()) * 0.5f);
            ImGui::PushFont(fonts.semibold, 0);
            ImGui::TextUnformatted("Theme");
            ImGui::PopFont();
            ImGui::SameLine(ImGui::GetCursorPosX() + w - segW);
            ImGui::SetCursorPosY(y);
            DrawThemePicker(segW);
            ImGui::Separator();
        }
        ui::SettingRow("Add Iconger to the Start menu",
                       "Find it by searching \"Iconger\" in Windows, like any other app.", &m_settings.startMenuShortcut);
        ui::SettingRow("Check for updates", "When Iconger opens, it looks for a newer version on GitHub and asks before installing it.",
                       &m_settings.checkUpdates);
        ui::EndCard();
    }

    ImGui::Dummy(ImVec2(0, S(6)));
    bool start = false, tour = false;
    {
        anim::Rise r(n++);
        ImGui::SetCursorPosX(x0);
        tour = ui::Button("Show me around", ICON_ARROW_RIGHT, ui::ButtonKind::Primary, ImVec2(colW, S(42))) ||
               ImGui::IsKeyPressed(ImGuiKey_Enter);
        ImGui::Dummy(ImVec2(0, S(2)));
        const char* skip = "Skip the tour";
        float tw = ImGui::CalcTextSize(skip).x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SetCursorPosX(x0 + (colW - tw) * 0.5f);
        start = ui::Button(skip, nullptr, ui::ButtonKind::Ghost) || tour;
        ImGui::PushFont(nullptr, fontSmall);
        centered("You can change these, and take the tour again, in Settings.", textMuted);
        ImGui::PopFont();
    }
    if (start && m_replayWelcome) { // "Take the tour again": nothing to set up
        m_replayWelcome = false;
        if (tour) SetTourStep(0);
    } else if (start) {
        if (tour) SetTourStep(0);
        m_settings.welcomed = true;
        m_settings.lastSeenVersion = Utf8ToWide(ICONGER_VERSION); // no "What's new" for a first install
        m_settings.Save();
        if (m_settings.startMenuShortcut) EnsureStartMenuShortcut(ExePath());
        else RemoveStartMenuShortcut();
        if (m_settings.checkUpdates) StartUpdateCheck(false);
        m_startedAt = ImGui::GetTime(); // the main window's menu rises in now
    }

    // centre vertically next frame (the content's height is only known once drawn)
    float h = ImGui::GetCursorPosY() - top;
    if (std::fabs(h - m_welcomeHeight) > 1.0f) ui::KeepAnimating(0.1f);
    m_welcomeHeight = h;
    ImGui::Dummy(ImVec2(0, S(16)));
    ImGui::EndChild();
}

// ============================================================================
// What's new (once after each update)
// ============================================================================

void App::DrawWhatsNew()
{
    anim::Scene("whatsnew");
    ImGui::SetCursorPos(ImVec2(0, 0));
    ImGui::BeginChild("##whatsnew", ImVec2(0, 0), 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    const float winW = ImGui::GetWindowWidth(), winH = ImGui::GetWindowHeight();
    const float colW = std::min(S(560), winW - S(48));
    const float x0 = (winW - colW) * 0.5f;
    const float top = std::max(m_titleH, (winH - m_whatsNewHeight) * 0.5f);
    ImGui::SetCursorPos(ImVec2(x0, top));

    auto centered = [&](const char* s, ImU32 col) {
        ImGui::SetCursorPosX(x0 + std::max(0.0f, (colW - ImGui::CalcTextSize(s).x) * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(s);
        ImGui::PopStyleColor();
    };
    {
        const float logo = S(56);
        ImGui::SetCursorPosX(x0 + (colW - logo) * 0.5f);
        ImVec2 lp = ImGui::GetCursorScreenPos();
        anim::Block b = anim::Begin();
        ui::Logo(logo);
        float t = anim::Enter(0, 0.0f, 0.5f);
        float s = anim::Enabled() ? 0.55f + 0.45f * anim::EaseOutBack(std::min(1.0f, anim::SceneTime() / 0.5f), 2.2f) : 1.0f;
        anim::End(b, t, ImVec2(0, 0), s, ImVec2(lp.x + logo * 0.5f, lp.y + logo * 0.5f));
    }
    ImGui::Dummy(ImVec2(0, S(4)));
    {
        anim::Rise r(2);
        ImGui::PushFont(fonts.bold, 26.0f);
        centered("What's new in Iconger " ICONGER_VERSION, text);
        ImGui::PopFont();
    }
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(4));
    {
        anim::Rise r(3);
        centered("Iconger was updated. Here's what changed.", textSecondary);
    }
    ImGui::Dummy(ImVec2(0, S(10)));
    {
        anim::Rise r(4, 18.0f);
        ImGui::SetCursorPosX(x0);
        // the notes scroll inside the card if they're long
        const float maxNotesH = std::max(S(160), winH - m_titleH - S(300));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, card);
        ImGui::PushStyleColor(ImGuiCol_Border, border);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(20), S(16)));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, S(12));
        ImGui::SetNextWindowSizeConstraints(ImVec2(colW, 0), ImVec2(colW, maxNotesH));
        ImGui::BeginChild("##notes", ImVec2(colW, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding |
                          ImGuiChildFlags_AutoResizeY);
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
        DrawReleaseNotes(m_notes);
        ImGui::EndChild();
    }
    ImGui::Dummy(ImVec2(0, S(8)));
    bool done = false;
    {
        anim::Rise r(5);
        ImGui::SetCursorPosX(x0);
        done = ui::Button("Continue", ICON_ARROW_RIGHT, ui::ButtonKind::Primary, ImVec2(colW, S(42))) ||
               ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape);
    }
    if (done) {
        m_showWhatsNew = false;
        m_settings.lastSeenVersion = Utf8ToWide(ICONGER_VERSION);
        m_settings.Save();
        m_startedAt = ImGui::GetTime(); // the main window's menu rises in now
    }

    float h = ImGui::GetCursorPosY() - top;
    if (std::fabs(h - m_whatsNewHeight) > 1.0f) ui::KeepAnimating(0.1f);
    m_whatsNewHeight = h;
    ImGui::Dummy(ImVec2(0, S(16)));
    ImGui::EndChild();
}
