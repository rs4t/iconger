// "Restore" page.
#include "app_internal.h"

using namespace appui;
using Microsoft::WRL::ComPtr;

// ============================================================================
// Restore page
// ============================================================================

const Texture& App::OriginalIcon(const std::wstring& key, const std::wstring& path, int index, const std::wstring& shellItem)
{
    auto it = m_origIcons.find(key);
    if (it != m_origIcons.end()) return it->second;
    Image img;
    const int px = (int)std::lround(S(32));
    if (!(!path.empty() && LoadIconImage(ExpandEnv(path), index, px, img)) && !shellItem.empty())
        LoadShellItemImage(shellItem, px, img); // e.g. Store apps and File Explorer: no file to read
    return m_origIcons[key] = Texture(img); // empty texture = placeholder tile
}

void App::DrawRestorePage()
{
    float x0 = ImGui::GetCursorPosX();
    float avail = ImGui::GetContentRegionAvail().x;
    const auto& backups = m_backup.Entries();
    const bool start = HasStartButtonColor(); // EXPERIMENTAL Start button
    const size_t total = backups.size() + m_winRules.All().size() + start;
    {
        anim::Rise rise(0);
        ImGui::BeginGroup();
        ImGui::PushFont(fonts.bold, fontH1);
        ImGui::TextUnformatted("Restore");
        ImGui::PopFont();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(8));
        ImGui::PushStyleColor(ImGuiCol_Text, textSecondary);
        ImGui::TextUnformatted("Iconger saved every original icon before changing it.");
        ImGui::PopStyleColor();
        ImGui::EndGroup();

        if (total > 0) {
            float bw = S(150);
            ImGui::SameLine(x0 + avail - bw);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + S(8));
            if (ui::Button("Restore all", ICON_ROTATE_CCW, ui::ButtonKind::Danger, ImVec2(bw, 0))) m_openRestoreAll = true;
        }
    }
    ImGui::Dummy(ImVec2(0, S(2)));

    if (total == 0) {
        anim::Rise rise(1);
        ui::BeginCard("##none");
        ui::IconTile(ICON_ARCHIVE, success, successSoft, S(44));
        ImGui::SameLine(0, S(14));
        ImGui::BeginGroup();
        ui::Heading("Nothing to restore", "Every pinned shortcut still has its original icon.");
        ImGui::EndGroup();
        ui::EndCard();
        return;
    }

    {
        anim::Rise rise(1);
        ImGui::SetNextItemWidth(avail);
        std::string hint = ICON_SEARCH "  Search " + std::to_string(total) + " changed icon" + (total == 1 ? "" : "s");
        ImGui::PushStyleColor(ImGuiCol_FrameBg, card);
        ImGui::InputTextWithHint("##restoresearch", hint.c_str(), m_restoreSearch, sizeof(m_restoreSearch));
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, S(2)));

    // one row per changed icon: what it has now -> what it goes back to, name, why, button
    struct Row {
        std::string name, sub;
        const Texture* now = nullptr;
        const Texture* orig = nullptr;
        bool experimental = false;
        bool forget = false;   // no longer pinned: nothing to restore, only forget the backup
        bool start = false;    // the Start button
        std::wstring lnk, exe; // what the button acts on
    };
    std::vector<Row> rows;
    std::wstring folder = GetPinnedShortcutsFolder();
    for (const auto& [key, b] : backups) {
        Row r;
        r.lnk = folder + L"\\" + key;
        const Entry* entry = nullptr;
        for (const auto& e : m_entries)
            if (_wcsicmp(e.sc.lnkPath.c_str(), r.lnk.c_str()) == 0) entry = &e;
        r.name = entry ? U8(entry->sc.displayName) : U8(FileStem(key));
        r.forget = !entry;
        if (entry) {
            r.now = &entry->icon;
            // empty iconPath = the shortcut had no icon of its own: the program's icon
            // (or the app itself, asked from Windows, when there's no program file)
            const std::wstring app = entry->sc.aumid.empty() ? L"" : AppsFolderPath(entry->sc.aumid);
            r.orig = b.iconPath.empty() ? &OriginalIcon(key, app.empty() ? entry->sc.targetPath : L"", 0, app)
                                        : &OriginalIcon(key, b.iconPath, b.iconIndex, app);
            r.sub = "Original: " + (b.iconPath.empty() || IsOwnIconFile(b.iconPath) ? std::string("the app's own icon")
                                   : U8(FileStem(b.iconPath) + LowerExt(b.iconPath)) + (b.iconIndex ? " #" + std::to_string(b.iconIndex) : ""));
        } else {
            r.sub = "No longer pinned";
        }
        rows.push_back(std::move(r));
    }
    // EXPERIMENTAL: running apps that aren't pinned. Nothing on disk was changed for
    // them, so "restoring" just removes the rule and gives open windows their icons back.
    for (const auto& [exe, ico] : m_winRules.All()) {
        Row r;
        r.exe = exe;
        r.name = U8(ExeDisplayName(exe));
        r.experimental = true;
        // the app may not be running now: read both icons from the files
        r.now = &OriginalIcon(L"now:" + exe + L"|" + ico, ico, 0); // keyed by the icon file, so a new icon shows
        r.orig = &OriginalIcon(L"run:" + exe, exe, 0);
        r.sub = m_settings.unpinnedIcons ? "Not pinned: applied while Iconger runs"
                                         : "Not pinned: paused (the experimental feature is off)";
        rows.push_back(std::move(r));
    }
    if (start) {
        Row r;
        r.start = r.experimental = true;
        r.name = "Start";
        for (const auto& e : m_entries)
            if (e.sc.startButton) r.now = &e.icon;
        auto it = m_origIcons.find(L"start");
        if (it == m_origIcons.end()) it = m_origIcons.emplace(L"start", Texture(StockStartLogo((int)std::lround(S(32))))).first;
        r.orig = &it->second;
        r.sub = "Start button: recoloured while Iconger runs";
        rows.insert(rows.begin(), std::move(r));
    }
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row& r) { return !ContainsNoCase(r.name, m_restoreSearch); }),
               rows.end());

    std::wstring restoreLnk, forgetLnk, restoreExe;
    bool restoreStart = false;
    ImGui::BeginChild("##list", ImVec2(0, 0), 0, ImGuiWindowFlags_NoBackground);
    if (rows.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, textSecondary);
        ImGui::Text("Nothing matches \"%s\".", m_restoreSearch);
        ImGui::PopStyleColor();
    } else {
        anim::Rise rise(2, 16.0f);
        const float rowH = S(64), w = ImGui::GetContentRegionAvail().x;
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + rowH * rows.size()), card, S(12));
        for (int i = 0; i < (int)rows.size(); ++i) {
            const Row& r = rows[i];
            ImVec2 p(p0.x, p0.y + rowH * i);
            ImGui::PushID(i);
            ImGui::SetCursorScreenPos(p);
            ImGui::InvisibleButton("##row", ImVec2(w, rowH), ImGuiButtonFlags_AllowOverlap);
            const float hov = anim::Smooth(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.0f : 0.0f, 16.0f);
            if (hov > 0.01f) {
                ImDrawFlags corners = (i == 0 ? ImDrawFlags_RoundCornersTop : 0) | (i + 1 == (int)rows.size() ? ImDrawFlags_RoundCornersBottom : 0);
                dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH), FadeCol(cardHover, hov), S(12), corners ? corners : ImDrawFlags_RoundCornersNone);
            }
            if (i > 0) dl->AddLine(ImVec2(p.x + S(16), p.y), ImVec2(p.x + w - S(16), p.y), border, S(1));

            // now -> original
            float big = S(32), thumb = S(24), x = p.x + S(18);
            ImVec2 a(x, p.y + (rowH - big) * 0.5f);
            if (r.now && *r.now) dl->AddImage(r.now->Id(), a, ImVec2(a.x + big, a.y + big));
            else dl->AddRectFilled(a, ImVec2(a.x + big, a.y + big), accentBg, S(7));
            x += big + S(6);
            ImVec2 as = ImGui::CalcTextSize(ICON_ARROW_RIGHT);
            if (!r.forget) dl->AddText(ImVec2(x, p.y + (rowH - as.y) * 0.5f), textMuted, ICON_ARROW_RIGHT);
            x += as.x + S(6);
            ImVec2 b(x, p.y + (rowH - thumb) * 0.5f);
            if (!r.forget) {
                if (r.orig && *r.orig) dl->AddImage(r.orig->Id(), b, ImVec2(b.x + thumb, b.y + thumb), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 200));
                else dl->AddRectFilled(b, ImVec2(b.x + thumb, b.y + thumb), accentBg, S(5));
            }
            x += thumb + S(18);

            // name (+ purple dot) and subtitle
            float btnW = S(110), textW = p.x + w - btnW - S(32) - x;
            ImGui::PushFont(fonts.semibold, 0);
            float ny = p.y + S(12);
            ImGui::RenderTextEllipsis(dl, ImVec2(x, ny), ImVec2(x + textW, ny + S(20)), x + textW, r.name.c_str(), nullptr, nullptr);
            float nameW = std::min(textW, ImGui::CalcTextSize(r.name.c_str()).x);
            ImGui::PopFont();
            if (r.experimental)
                dl->AddCircleFilled(ImVec2(x + nameW + S(9), ny + ImGui::GetFontSize() * 0.5f + S(1)), S(3.5f), violet);
            ImGui::PushFont(nullptr, fontSmall);
            ImGui::PushStyleColor(ImGuiCol_Text, r.experimental ? violet : textSecondary);
            float sy = p.y + S(35);
            ImGui::RenderTextEllipsis(dl, ImVec2(x, sy), ImVec2(x + textW, sy + S(18)), x + textW, r.sub.c_str(), nullptr, nullptr);
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::SetCursorScreenPos(ImVec2(p.x + w - btnW - S(16), p.y + (rowH - ImGui::GetFrameHeight()) * 0.5f));
            if (r.forget) {
                if (ui::Button("Forget", ICON_X, ui::ButtonKind::Ghost, ImVec2(btnW, 0))) forgetLnk = r.lnk;
                ui::Tooltip("This shortcut isn't pinned any more. Forget its saved original icon.");
            } else if (ui::Button("Restore", ICON_UNDO, ui::ButtonKind::Secondary, ImVec2(btnW, 0))) {
                if (r.start) restoreStart = true;
                else if (r.exe.empty()) restoreLnk = r.lnk;
                else restoreExe = r.exe;
            }
            ImGui::PopID();
        }
        dl->AddRect(p0, ImVec2(p0.x + w, p0.y + rowH * rows.size()), border, S(12), S(1));
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + rowH * rows.size()));
        ImGui::Dummy(ImVec2(w, S(8)));
    }
    ImGui::EndChild();

    // mutate after iterating the maps
    if (!restoreExe.empty()) {
        std::string name = U8(ExeDisplayName(restoreExe));
        RestoreRunningApp(restoreExe);
        ui::Toast(ui::ToastKind::Success, "Restored the original icon of " + name + ".");
    }
    if (!restoreLnk.empty()) RestoreOriginal(restoreLnk);
    if (restoreStart) {
        RestoreStartButton();
        ui::Toast(ui::ToastKind::Success, "The Start button has its own colours again.");
    }
    if (!forgetLnk.empty()) { m_backup.Remove(forgetLnk); m_backup.Save(); }
}
