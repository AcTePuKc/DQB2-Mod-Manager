#pragma once

#include "../mod_manager.h"

class TimeAndClockMod : public IDQB2Mod {
public:
    std::string GetId() const override { return "time_and_clock"; }
    std::string GetName() const override { return "World Clock & Time Tweaks"; }
    std::string GetAuthor() const override { return "DQB2 Mod Loader"; }
    std::string GetVersion() const override { return "1.0.0"; }
    std::string GetDescription() const override {
        return "Shows a subtle in-game clock HUD and lets you freeze, skip, or speed up time of day.";
    }
    bool DefaultEnabled() const override { return true; }

    void OnTick(float dt, DQB2Mem::MemoryBridge& mem) override;
    void OnRenderTab(DQB2Mem::MemoryBridge& mem) override;
    void OnRenderHud(DQB2Mem::MemoryBridge& mem) override;
    void LoadConfig(const nlohmann::json& j) override;
    nlohmann::json SaveConfig() const override;

    bool IsTimeFrozenByUser() const { return m_enabled && m_freezeTime; }

private:
    bool  m_showHudClock = true;
    bool  m_freezeTime = false;
    float m_frozenTime = 400.0f;
    float m_timeScale = 1.0f; // 1.0 = normal, >1.0 = fast-forward
};
