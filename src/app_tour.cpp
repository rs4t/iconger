// Guided tour: dims the window except one part of the real UI and explains it in a small
// card, step by step. Shown after the welcome screen, or again from Settings. It only looks:
// it may open an app's editor to show it, but never applies or changes anything.
#include "app_internal.h"

using namespace appui;

namespace {

struct TourStep {
    int target; // App::TourTarget
    const char* title;
    const char* body;
};

const TourStep kSteps[] = {
    { 0, "This is your taskbar",
      "Every app you've pinned, in the same order as on your real taskbar. Apps with a purple dot are running "
      "but not pinned: changing those is experimental." },
    { 1, "Pick a new icon",
      "The app's own icons, about 40,000 from icon libraries, or your own files. Click one to preview it." },
    { 2, "Preview, tweak, apply",
      "Adjust the colours if you like, then press Apply. Until then nothing changes, and the taskbar above "
      "shows how it will look." },
    { 3, "Undo any time",
      "Iconger saves every original icon first. Restore puts one back, or all of them at once." },
    { 4, "Quick actions",
      "Your custom icons at a glance, the update status, the theme, and a fix for icons that don't update." },
    { 5, "That's it",
      "More options are in Settings. You can take this tour again from there any time." },
};
constexpr int kStepCount = (int)std::size(kSteps);

bool IsEditorStep(int step) { return step == 1 || step == 2; }

} // namespace

void App::SetTourStep(int step)
{
    if (step >= kStepCount) step = -1;
    // the editor steps need an app to open; without any pins, skip them
    int pin = -1;
    for (int i = 0; i < (int)m_entries.size() && pin < 0; ++i)
        if (m_entries[i].sc.onTaskbar && !m_entries[i].sc.running && !m_entries[i].sc.startButton) pin = i;
    if (step >= 0 && IsEditorStep(step) && pin < 0 && m_editing < 0)
        step = step > m_tourStep ? 3 : 0;

    if (step < 0) { // done or skipped: leave things as they were
        if (m_tourOpenedEditor) CloseEditor();
        m_tourOpenedEditor = false;
        if (m_tourStep >= 0) m_page = Page::Pinned;
        m_tourStep = -1;
        return;
    }
    m_tourStep = step;
    m_tourStepAt = ImGui::GetTime();
    if (step <= 2) m_page = Page::Pinned;
    if (step == 0 && m_tourOpenedEditor) { CloseEditor(); m_tourOpenedEditor = false; }
    if (IsEditorStep(step) && m_editing < 0) { OpenEditor(pin); m_tourOpenedEditor = true; }
    ui::KeepAnimating(0.5f);
}

void App::DrawTour()
{
    if (m_tourStep < 0 || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return; // a dialog goes first
    const TourStep& st = kSteps[m_tourStep];
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec4 r = m_tourRect[st.target];
    const bool have = r.z > r.x; // drawn this frame (it may need one frame after a page switch)

    // the spotlight glides from one target to the next
    const float pad = S(6);
    ImVec4 target = have ? ImVec4(r.x - pad, r.y - pad, r.z + pad, r.w + pad)
                         : ImVec4(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f,
                                  vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f);
    const float speed = 12.0f;
    ImVec4 h(anim::Smooth("##tx0", target.x, speed), anim::Smooth("##ty0", target.y, speed),
             anim::Smooth("##tx1", target.z, speed), anim::Smooth("##ty1", target.w, speed));

    // a full-window layer: dims everything but the spotlight and swallows clicks around it
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("##tourdim", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float fade = anim::EnterAt(m_tourStepAt, 0, 0.0f, 0.2f);
    const ImU32 dim = IsDark() ? IM_COL32(6, 6, 12, 150) : IM_COL32(20, 20, 30, 90);
    const ImVec2 v0 = vp->Pos, v1(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    dl->AddRectFilled(v0, ImVec2(v1.x, h.y), dim);                    // above
    dl->AddRectFilled(ImVec2(v0.x, h.w), v1, dim);                    // below
    dl->AddRectFilled(ImVec2(v0.x, h.y), ImVec2(h.x, h.w), dim);      // left
    dl->AddRectFilled(ImVec2(h.z, h.y), ImVec2(v1.x, h.w), dim);      // right
    if (have) dl->AddRect(ImVec2(h.x, h.y), ImVec2(h.z, h.w), FadeCol(primary, fade), S(12), S(2));
    ImGui::End();

    // the step card: beside a sidebar target, else below it (or above when there's no room)
    const float cardW = S(330), gap = S(14);
    ImVec2 pos;
    const bool tall = h.w - h.y > vp->Size.y * 0.5f;
    if (h.z < vp->Pos.x + vp->Size.x * 0.3f) {
        pos = ImVec2(h.z + gap, std::min(h.y, v1.y - m_tourCardH - gap));
    } else if (tall && h.x - gap - cardW > v0.x + gap) { // e.g. the icon picker: beside it, on the left
        pos = ImVec2(h.x - gap - cardW, h.y + S(40));
    } else if (tall && h.z + gap + cardW < v1.x - gap) {
        pos = ImVec2(h.z + gap, h.y + S(40));
    } else if (h.w + gap + m_tourCardH < v1.y - gap) {
        pos = ImVec2((h.x + h.z) * 0.5f - cardW * 0.5f, h.w + gap);
    } else if (h.y - gap - m_tourCardH > v0.y + gap) {
        pos = ImVec2((h.x + h.z) * 0.5f - cardW * 0.5f, h.y - gap - m_tourCardH);
    } else { // the target fills the window: sit inside it, bottom right
        pos = ImVec2(h.z - cardW - gap * 2, h.w - m_tourCardH - gap * 2);
    }
    pos.x = std::clamp(pos.x, v0.x + gap, v1.x - cardW - gap);
    pos.y = std::clamp(pos.y, v0.y + gap, std::max(v0.y + gap, v1.y - m_tourCardH - gap));

    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(ImVec2(cardW, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, card);
    ImGui::PushStyleColor(ImGuiCol_Border, borderStrong);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(18), S(16)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, S(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, S(1));
    ImGui::Begin("##tourcard", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    ImGui::PushFont(fonts.semibold, fontSmall);
    ImGui::PushStyleColor(ImGuiCol_Text, primary);
    ImGui::Text("Step %d of %d", m_tourStep + 1, kStepCount);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(4));
    ImGui::PushTextWrapPos(cardW - S(36));
    ui::Heading(st.title, st.body);
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, S(2)));

    int go = 0; // -1 back, +1 next, 2 skip
    ImGui::PushFont(nullptr, fontSmall);
    ImGui::PushStyleColor(ImGuiCol_TextLink, textSecondary);
    const bool last = m_tourStep == kStepCount - 1;
    if (!last && ImGui::TextLink("Skip tour")) go = 2;
    ImGui::PopStyleColor();
    ImGui::PopFont();
    const float bw = S(84), avail = cardW - S(36);
    ImGui::SameLine(avail - (m_tourStep > 0 ? bw * 2 + S(8) : bw) + S(18));
    const float btnY = ImGui::GetCursorPosY() - S(6);
    ImGui::SetCursorPosY(btnY);
    if (m_tourStep > 0) {
        if (ui::Button("Back", nullptr, ui::ButtonKind::Secondary, ImVec2(bw, 0))) go = -1;
        ImGui::SameLine(0, S(8));
        ImGui::SetCursorPosY(btnY);
    }
    if (ui::Button(last ? "Done" : "Next", nullptr, ui::ButtonKind::Primary, ImVec2(bw, 0))) go = 1;

    // keyboard: Enter / Right = next, Left = back, Esc = skip
    if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_RightArrow)) go = 1;
    else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && m_tourStep > 0) go = -1;
    else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) go = 2;

    m_tourCardH = ImGui::GetWindowHeight();
    float grow = anim::Enabled() ? 0.96f + 0.04f * anim::EaseOutBack(fade) : 1.0f;
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    anim::TransformWindow(w, fade, ImVec2(0, (1 - fade) * S(8)), grow, ImVec2(w->Pos.x + w->Size.x * 0.5f, w->Pos.y + w->Size.y * 0.5f));
    ImGui::End();

    if (go == 2) SetTourStep(-1);
    else if (go != 0) SetTourStep(m_tourStep + go);
}
