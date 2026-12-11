// "Pinned apps" page: a copy of the taskbar at the top, the editor (or a hint) below it.
#include "app_internal.h"

using namespace appui;
using Microsoft::WRL::ComPtr;

// ============================================================================
// Pinned apps page
// ============================================================================

void App::DrawPinnedPage()
{
    // header
    float x0 = ImGui::GetCursorPosX(); // SameLine(x) counts from the window edge, not the padded content
    float avail = ImGui::GetContentRegionAvail().x;
    {
        anim::Rise rise(0);
        ImGui::BeginGroup();
        ImGui::PushFont(fonts.bold, fontH1);
        ImGui::TextUnformatted("Pinned apps");
        ImGui::PopFont();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(8));
        ImGui::PushStyleColor(ImGuiCol_Text, textSecondary);
        ImGui::TextUnformatted("This is your taskbar. Click an app to change its icon.");
        ImGui::PopStyleColor();
        ImGui::EndGroup();

        float btn = ImGui::GetFontSize() + ImGui::GetStyle().FramePadding.y * 2;
        const int buttons = HasAccentTint() ? 3 : 2;
        ImGui::SameLine(x0 + avail - btn * buttons - ImGui::GetStyle().ItemSpacing.x * (buttons - 1));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + S(6));
        const float btnY = ImGui::GetCursorPosY();
        if (buttons == 3) { // EXPERIMENTAL accent tint (on in Settings)
            if (ui::IconButton("##tint", ICON_PALETTE, "Accent tint: which apps, how strong")) ImGui::OpenPopup("##tintpop");
            DrawTintPopup();
            ImGui::SameLine();
            ImGui::SetCursorPosY(btnY);
        }
        if (ui::IconButton("##reload", ICON_REFRESH, "Reload the list (F5)")) Reload();
        ImGui::SameLine();
        ImGui::SetCursorPosY(btnY);
        if (ui::IconButton("##folder", ICON_FOLDER_OPEN, "Open the pinned shortcuts folder"))
            OpenPath(GetPinnedShortcutsFolder());
    }
    ImGui::Dummy(ImVec2(0, S(2)));

    const bool anyOnBar = std::any_of(m_entries.begin(), m_entries.end(),
                                      [](const Entry& e) { return !e.sc.startButton && (e.sc.onTaskbar || e.sc.running); });
    if (!anyOnBar && m_editing < 0) {
        anim::Rise rise(1);
        ui::BeginCard("##empty");
        ui::IconTile(ICON_PIN, primary, primarySoft, S(44));
        ImGui::SameLine(0, S(14));
        ImGui::BeginGroup();
        ui::Heading("No pinned apps found", "Pin an app to the taskbar (right-click it > Pin to taskbar), then press F5.");
        ImGui::EndGroup();
        ui::EndCard();
        return;
    }

    {
        anim::Rise rise(1);
        DrawTaskbarStrip(avail);
    }

    // under the bar: leftovers to clean up (left), what the purple dot means (right)
    {
        anim::Rise rise(2);
        int leftovers = (int)std::count_if(m_entries.begin(), m_entries.end(),
                                           [](const Entry& e) { return !e.sc.onTaskbar && !e.sc.running; });
        bool anyRunning = std::any_of(m_entries.begin(), m_entries.end(), [](const Entry& e) { return e.sc.running; });
        ImGui::PushFont(nullptr, fontSmall);
        float lineY = ImGui::GetCursorPosY();
        if (leftovers > 0) {
            ImGui::PushStyleColor(ImGuiCol_Text, textMuted);
            ImGui::Text("%d leftover shortcut%s", leftovers, leftovers == 1 ? "" : "s");
            ImGui::PopStyleColor();
            ui::Tooltip("Windows left these behind when an app was re-pinned. The taskbar ignores them.");
            ImGui::SameLine(0, S(10));
            ImGui::PushStyleColor(ImGuiCol_TextLink, primary);
            if (ImGui::TextLink("Clean up")) m_openCleanup = true;
            ImGui::PopStyleColor();
        }
        if (anyRunning) {
            const char* legend = "Not pinned (experimental)";
            float tw = ImGui::CalcTextSize(legend).x, dot = S(8);
            ImGui::SameLine(x0 + avail - tw);
            ImGui::SetCursorPosY(lineY);
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x - dot, p.y + ImGui::GetFontSize() * 0.5f + S(1)),
                                                        dot * 0.5f, violet);
            ImGui::PushStyleColor(ImGuiCol_Text, textSecondary);
            ImGui::TextUnformatted(legend);
            ImGui::PopStyleColor();
        }
        if (leftovers == 0 && !anyRunning) ImGui::Dummy(ImVec2(0, 0));
        ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(0, S(2)));

    if (m_editing >= 0) {
        DrawEditor();
        return;
    }
    // nothing picked yet: a quiet hint in a dashed frame
    anim::Rise rise(3);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 size(avail, std::max(S(160), ImGui::GetContentRegionAvail().y - S(4)));
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    DashedRect(dl, p, ImVec2(p.x + size.x, p.y + size.y), border, S(6), S(1));
    const char* title = "Pick an app on the taskbar";
    const char* sub = "Nothing changes until you press Apply. You can restore the original any time.";
    ImGui::PushFont(fonts.semibold, fontH2);
    ImVec2 ts = ImGui::CalcTextSize(title);
    float cy = p.y + size.y * 0.5f - ts.y;
    dl->AddText(ImVec2(p.x + (size.x - ts.x) * 0.5f, cy), text, title);
    ImGui::PopFont();
    ImVec2 ss = ImGui::CalcTextSize(sub);
    dl->AddText(ImVec2(p.x + (size.x - ss.x) * 0.5f, cy + ts.y + S(6)), textSecondary, sub);
}

// EXPERIMENTAL accent tint: a popover under its header button (the last item drawn).
void App::DrawTintPopup()
{
    static double openedAt = -100, listAt = -100; // the popover, and the "Chosen apps" list
    const ImVec2 anchor(ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y + S(8));
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Appearing, ImVec2(1, 0));
    ImGui::SetNextWindowSize(ImVec2(S(340), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(20), S(18)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, S(12));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, card);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    const bool open = ImGui::BeginPopup("##tintpop", ImGuiWindowFlags_NoMove);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    if (!open) return;
    if (ImGui::IsWindowAppearing()) openedAt = listAt = ImGui::GetTime();

    ui::Heading("Accent tint", "Icons take on Windows' accent colour and follow it when it changes.");
    ImGui::Dummy(ImVec2(0, S(2)));

    // All / Chosen: the segmented control of the editor, its pill sliding to the choice
    bool changed = false;
    const bool all = AccentTintAll();
    {
        const char* names[] = { "All apps", "Chosen apps" };
        const char* tips[] = { "Every app on the taskbar, also ones you pin later", "Only the apps you turn on below" };
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = S(36), tw = (w - S(8)) * 0.5f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, S(10));
        const float px = p.x + S(4) + tw * anim::Smooth("##tintpill", all ? 0.0f : 1.0f, 16.0f);
        dl->AddRectFilled(ImVec2(px, p.y + S(4)), ImVec2(px + tw, p.y + h - S(4)), card, S(7));
        dl->AddRect(ImVec2(px, p.y + S(4)), ImVec2(px + tw, p.y + h - S(4)), border, S(7), S(1));
        for (int i = 0; i < 2; ++i) {
            const bool active = (i == 0) == all;
            ImGui::SetCursorScreenPos(ImVec2(p.x + S(4) + tw * i, p.y + S(4)));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, S(7));
            if (ui::Button(names[i], nullptr, active ? ui::ButtonKind::Selected : ui::ButtonKind::Ghost, ImVec2(tw, h - S(8))) && !active) {
                SetAccentTintAll(i == 0);
                changed = true;
                listAt = ImGui::GetTime();
            }
            ImGui::PopStyleVar();
            ui::Tooltip(tips[i]);
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + S(14)));
    }

    float v = AccentTintStrength();
    const bool moved = ui::Slider("Strength", &v, 0, 100, 70, "%.0f%%");
    if (moved) SetAccentTintStrength(v); // the taskbar follows while you drag
    // Iconger's own icons are made again once you let go, or on a double-click reset
    changed |= ImGui::IsItemDeactivated() || (moved && !ImGui::IsItemActive());

    if (!AccentTintAll()) {
        ImGui::Dummy(ImVec2(0, S(6)));
        SectionLabel("APPS");
        std::vector<int> rows;
        for (int i = 0; i < (int)m_entries.size(); ++i) {
            const auto& sc = m_entries[i].sc;
            if (sc.startButton || sc.onTaskbar || sc.running) rows.push_back(i);
        }
        const float rowH = S(40), icon = S(22), tgW = S(40), tgH = S(22);
        ImGui::BeginChild("##tintapps", ImVec2(0, std::min(rowH * rows.size(), S(280))), 0, ImGuiWindowFlags_NoBackground);
        for (int n = 0; n < (int)rows.size(); ++n) {
            const Entry& e = m_entries[rows[n]];
            const std::wstring id = EntryAppId(e.sc);
            bool on = IsAccentTinted(id);
            anim::Rise rise(listAt, std::min(n, 8), 8.0f); // rows rise in one after another, like the editor's
            ImGui::PushID(rows[n]);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            // hover fill first, so the switch draws over it
            const bool hov = !id.empty() && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p, ImVec2(p.x + w, p.y + rowH));
            const float fill = anim::Smooth(ImGui::GetID("##hl"), hov ? 1.0f : 0.0f, 18.0f);
            if (fill > 0.01f) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH), FadeCol(accentBg, fill), S(8));
            ImGui::BeginDisabled(id.empty());
            // the whole row toggles; the switch on the right too
            bool flip = ImGui::InvisibleButton("##row", ImVec2(w - tgW - S(8), rowH));
            ImGui::SameLine(0, 0);
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - tgW - S(8), p.y + (rowH - tgH) * 0.5f));
            bool knob = on;
            flip |= ui::Toggle("##tint", &knob);
            ImGui::EndDisabled();
            if (id.empty()) ui::Tooltip("Iconger can't find this app on the taskbar yet. Try again in a moment.");
            if (flip) {
                SetAccentTinted(id, !on);
                changed = true;
            }
            const float alpha = id.empty() ? 0.4f : 1.0f;
            const ImVec2 ip(p.x + S(8), p.y + (rowH - icon) * 0.5f);
            if (e.icon) dl->AddImage(e.icon.Id(), ip, ImVec2(ip.x + icon, ip.y + icon), ImVec2(0, 0), ImVec2(1, 1), FadeCol(IM_COL32_WHITE, alpha));
            ImGui::PushFont(fonts.semibold, 0);
            ImGui::PushStyleColor(ImGuiCol_Text, FadeCol(text, alpha));
            const std::string name = U8(e.sc.displayName);
            ImGui::RenderTextEllipsis(dl, ImVec2(ip.x + icon + S(12), p.y + (rowH - ImGui::GetFontSize()) * 0.5f),
                                      ImVec2(p.x + w - tgW - S(16), p.y + rowH), p.x + w - tgW - S(16), name.c_str(), nullptr, nullptr);
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH));
            ImGui::Dummy(ImVec2(0, 0));
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
    if (changed) RefreshTintPreviews();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();

    // opens like the dialogs: a quick scale-up and fade, here from the button's corner
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    const float t = anim::EnterAt(openedAt, 0, 0.0f, 0.22f);
    const float grow = anim::Enabled() ? 0.94f + 0.06f * anim::EaseOutBack(std::min(1.0f, (float)(ImGui::GetTime() - openedAt) / 0.28f)) : 1.0f;
    anim::TransformWindow(win, t, ImVec2(0, (1 - t) * -S(6)), grow, ImVec2(win->Pos.x + win->Size.x, win->Pos.y));
    ImGui::EndPopup();
}

void App::DrawTaskbarStrip(float width)
{
    // What the taskbar shows, in its order: live pins, then running apps that aren't pinned.
    // An app being edited that isn't on the taskbar (a leftover opened from the command line) goes last.
    std::vector<int> row;
    for (int pass = 0; pass < 3; ++pass)
        for (int i = 0; i < (int)m_entries.size(); ++i) {
            const auto& sc = m_entries[i].sc;
            int kind = sc.running ? 1 : sc.onTaskbar ? 0 : 2;
            if (kind == pass && (pass < 2 || i == m_editing)) row.push_back(i);
        }

    const float h = S(64), slot = S(54), icon = S(28), pad = S(8);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    TourMark(TourTaskbar, p, ImVec2(p.x + width, p.y + h));
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), taskbarBg, S(12));
    dl->AddRect(p, ImVec2(p.x + width, p.y + h), border, S(12), S(1));

    // too many apps to fit: the strip scrolls sideways (mouse wheel), with faded edges
    // (on Windows 10 the Start button is a decoration of its own slot)
    const bool startEntry = !row.empty() && m_entries[row[0]].sc.startButton;
    const float total = slot * (row.size() + (startEntry ? 0 : 1));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##taskbar", ImVec2(width, h), 0,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar();
    const bool overflow = total > width - pad * 2;
    if (overflow && ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0)
        ImGui::SetScrollX(ImGui::GetScrollX() - ImGui::GetIO().MouseWheel * slot);
    dl = ImGui::GetWindowDrawList();
    float x = overflow ? pad : std::floor((width - total) * 0.5f);
    ImGui::SetCursorPos(ImVec2(x, 0));
    ImVec2 o = ImGui::GetCursorScreenPos();

    // Start button: a decoration on Windows 10, so it reads as the taskbar (on Windows 11
    // it's an entry of its own, first in the row)
    if (startEntry) {
        ImGui::Dummy(ImVec2(0, h)); // the tiles below continue from here (SameLine)
    } else {
        ImGui::Dummy(ImVec2(slot, h));
        float q = S(9), g = S(2);
        ImVec2 c(o.x + slot * 0.5f, o.y + h * 0.5f - S(2));
        for (int k = 0; k < 4; ++k) {
            ImVec2 a(c.x - q - g * 0.5f + (k % 2) * (q + g), c.y - q - g * 0.5f + (k / 2) * (q + g));
            dl->AddRectFilled(a, ImVec2(a.x + q, a.y + q), FadeCol(textMuted, 0.5f), S(2));
        }
    }

    int clicked = -1;
    for (int k = 0; k < (int)row.size(); ++k) {
        const int i = row[k];
        Entry& e = m_entries[i];
        const bool self = i == m_editing;
        ImGui::SameLine(0, 0);
        ImVec2 s = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##app", ImVec2(slot, h))) clicked = i;
        const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        const ImGuiID id = ImGui::GetItemID();
        ImGui::PopID();
        const float hov = anim::Smooth(id, hovered ? 1.0f : 0.0f, 18.0f);
        const float sel = anim::Smooth(id + 1, self ? 1.0f : 0.0f, 16.0f);
        const float press = anim::Smooth(id + 2, held ? 1.0f : 0.0f, 28.0f);
        const float done = EntryKey(e.sc) == m_appliedKey ? Bump(m_appliedAt, 0.6f) : 0.0f;

        // slot highlight: selected (or hovered)
        float fill = std::max(sel, hov * 0.6f);
        if (fill > 0.01f) dl->AddRectFilled(ImVec2(s.x + S(3), s.y + S(6)), ImVec2(s.x + slot - S(3), s.y + h - S(6)),
                                            FadeCol(accentBg, fill), S(8));

        // icon: the new one while editing; hops when picked, pops when applied, sinks when pressed
        const Texture& t = self && m_cand.taskbar ? m_cand.taskbar : e.icon;
        const float drawn = e.sc.startButton ? icon * 0.86f : icon; // the Start logo sits a little smaller
        ImVec2 ip(s.x + (slot - drawn) * 0.5f, s.y + (h - drawn) * 0.5f - S(3));
        if (self) ip.y -= S(5) * Bump(m_candAt, 0.32f);
        {
            anim::Block ib = anim::Begin();
            if (t) dl->AddImage(t.Id(), ip, ImVec2(ip.x + drawn, ip.y + drawn));
            else dl->AddRectFilled(ip, ImVec2(ip.x + drawn, ip.y + drawn), accentBg, S(6));
            anim::End(ib, 1.0f, ImVec2(0, 0), 1.0f - 0.08f * press + 0.25f * done,
                      ImVec2(ip.x + drawn * 0.5f, ip.y + drawn * 0.5f));
        }
        // purple dot: running, not pinned (experimental)
        if (e.sc.running) {
            ImVec2 dc(ip.x + icon - S(1), ip.y + S(1));
            dl->AddCircleFilled(dc, S(5.5f), taskbarBg);
            dl->AddCircleFilled(dc, S(4), violet);
        }
        // underline: short and grey for a running app, long and orange for the selected one
        float uw = S(6) + S(12) * sel;
        float ua = e.sc.running ? 1.0f : sel;
        if (ua > 0.01f)
            dl->AddRectFilled(ImVec2(s.x + (slot - uw) * 0.5f, s.y + h - S(10)), ImVec2(s.x + (slot + uw) * 0.5f, s.y + h - S(7)),
                              FadeCol(MixCol(textMuted, primary, sel), ua), S(2));

        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(10), S(7)));
            ImGui::BeginTooltip();
            ImGui::PushFont(fonts.semibold, 0);
            ImGui::TextUnformatted(U8(e.sc.displayName).c_str());
            ImGui::PopFont();
            ImGui::PushFont(nullptr, fontSmall);
            if (IsCustomized(e)) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(success), ICON_CHECK " Custom icon");
            if (e.sc.running) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(violet), "Not pinned (experimental)");
            if (e.sc.startButton) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(violet), "Start button (experimental)");
            ImGui::PopFont();
            ImGui::EndTooltip();
            ImGui::PopStyleVar();
        }
    }
    ImGui::SameLine(0, 0);
    ImGui::Dummy(ImVec2(overflow ? pad : 0, h));

    // fade the edges where more apps are scrolled out of view
    if (overflow) {
        ImDrawList* fg = ImGui::GetWindowDrawList();
        ImVec2 w0 = ImGui::GetWindowPos();
        float fw = S(28);
        ImU32 solid = taskbarBg, clear = FadeCol(taskbarBg, 0);
        if (ImGui::GetScrollX() > 1)
            fg->AddRectFilledMultiColor(ImVec2(w0.x + S(1), w0.y + S(1)), ImVec2(w0.x + fw, w0.y + h - S(1)), solid, clear, clear, solid);
        if (ImGui::GetScrollX() < ImGui::GetScrollMaxX() - 1)
            fg->AddRectFilledMultiColor(ImVec2(w0.x + width - fw, w0.y + S(1)), ImVec2(w0.x + width - S(1), w0.y + h - S(1)),
                                        clear, solid, solid, clear);
    }
    ImGui::EndChild();

    if (clicked >= 0) {
        const Entry& e = m_entries[clicked];
        if (clicked == m_editing) {
            CloseEditor(); // clicking the selected app again closes it
        } else if (e.sc.running && !m_settings.unpinnedIcons) {
            // needs the experimental feature first: ask, then open it
            m_pendingOpenKey = EntryKey(e.sc);
            m_openEnableUnpinned = true;
        } else {
            OpenEditor(clicked);
        }
    }
}
