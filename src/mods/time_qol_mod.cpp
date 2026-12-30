#include "time_qol_mod.h"
#include "imgui.h"
#include <cstdio>

void TimeAndClockMod::OnTick(float dt, DQB2Mem::MemoryBridge& mem) {
    if (!mem.IsInGame()) return;
    const auto& snap = mem.GetSnapshot();
    if (m_freezeTime) {
        mem.SetTimeOfDay(m_frozenTime);
    } else if (m_timeScale > 1.05f) {
        // DQB2 advances ~1 unit/sec normally; add extra time proportionally
        float extra = (m_timeScale - 1.0f) * dt * 1.0f;
        float next = snap.timeOfDay + extra;
        if (next >= 1199.0f) next -= 1199.0f;
        mem.SetTimeOfDay(next);
    }
}

void TimeAndClockMod::OnRenderTab(DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();
    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "World Clock & Time Controls");
    ImGui::Separator();

    ImGui::Checkbox("Show compact Clock HUD in-game", &m_showHudClock);

    if (!snap.inGame) {
        ImGui::Spacing();
        ImGui::TextDisabled("Load a save file to adjust live time of day.");
        return;
    }

    float tod = snap.timeOfDay;
    // Map 0..1200 -> 06:00..06:00 next day
    int totalMins = static_cast<int>((tod / 1200.0f) * 24.0f * 60.0f + 6.0f * 60.0f) % (24 * 60);
    int hh = totalMins / 60;
    int mm = totalMins % 60;
    ImGui::Text("Current In-Game Time: %02d:%02d  (raw %.1f / 1200)", hh, mm, tod);

    if (ImGui::SliderFloat("Set Time of Day", &tod, 0.0f, 1195.0f, "%.0f")) {
        mem.SetTimeOfDay(tod);
        if (m_freezeTime) m_frozenTime = tod;
    }

    if (ImGui::Button("Dawn (06:00)"))  { mem.SetTimeOfDay(10.0f);   m_frozenTime = 10.0f; }
    ImGui::SameLine();
    if (ImGui::Button("Noon (12:00)"))  { mem.SetTimeOfDay(300.0f);  m_frozenTime = 300.0f; }
    ImGui::SameLine();
    if (ImGui::Button("Dusk (18:00)"))  { mem.SetTimeOfDay(650.0f);  m_frozenTime = 650.0f; }
    ImGui::SameLine();
    if (ImGui::Button("Night (22:00)")) { mem.SetTimeOfDay(900.0f);  m_frozenTime = 900.0f; }

    ImGui::Spacing();
    if (ImGui::Checkbox("Freeze Time of Day", &m_freezeTime)) {
        m_frozenTime = snap.timeOfDay;
    }
    if (!m_freezeTime) {
        ImGui::SliderFloat("Day Speed Multiplier", &m_timeScale, 1.0f, 20.0f, "%.1fx");
        ImGui::TextDisabled("Tip: Speeding up days also accelerates Villager Life Sim aging!");
    }
}

void TimeAndClockMod::OnRenderHud(DQB2Mem::MemoryBridge& mem) {
    if (!m_showHudClock || !mem.IsInGame()) return;
    const auto& snap = mem.GetSnapshot();
    int totalMins = static_cast<int>((snap.timeOfDay / 1200.0f) * 24.0f * 60.0f + 6.0f * 60.0f) % (24 * 60);
    int hh = totalMins / 60;
    int mm = totalMins % 60;

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 10.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.72f);
    if (ImGui::Begin("##DQB2ClockHud", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Time %02d:%02d", hh, mm);
        ImGui::SameLine();
        ImGui::TextDisabled("| %s", DQB2Mem::MemoryBridge::GetIslandName(snap.currentIsland));
    }
    ImGui::End();
}

void TimeAndClockMod::LoadConfig(const nlohmann::json& j) {
    if (j.contains("showHudClock")) m_showHudClock = j["showHudClock"].get<bool>();
    if (j.contains("timeScale"))    m_timeScale    = j["timeScale"].get<float>();
}

nlohmann::json TimeAndClockMod::SaveConfig() const {
    return {
        { "showHudClock", m_showHudClock },
        { "timeScale",    m_timeScale }
    };
}
