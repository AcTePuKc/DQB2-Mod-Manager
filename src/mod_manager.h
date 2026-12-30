#pragma once
#include "companion_exports.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "dqb2_memory.h"
#include "json.hpp"
#include "dependency_resolver.h"
#include <map>

struct ToastNotification {
    std::string title;
    std::string message;
    float       remainingSeconds = 6.0f;
    float       totalSeconds = 6.0f;
};

class IDQB2Mod {
public:
    virtual ~IDQB2Mod() = default;

    virtual std::string GetId() const = 0;
    virtual std::string GetName() const = 0;
    virtual std::string GetAuthor() const = 0;
    virtual std::string GetVersion() const = 0;
    virtual std::string GetDescription() const = 0;
    virtual bool DefaultEnabled() const { return true; }
    virtual bool QueryFlag(const char*) const { return false; }
    virtual void* QueryInterface(const char*) { return nullptr; }
    virtual ModResolution::Mod GetLoadSpec() const {
        ModResolution::Mod spec;spec.id=GetId();spec.version=GetVersion();spec.legacy=true;return spec;
    }

    bool IsEnabled() const { return m_enabled; }
    void SetEnabled(bool enabled) {
        if (m_enabled == enabled) return;
        m_enabled = enabled;
        if (m_enabled) OnEnable();
        else OnDisable();
    }

    virtual void OnInit(const std::wstring& modsDir) {}
    virtual void OnEnable() {}
    virtual void OnDisable() {}
    virtual void OnTick(float dt, DQB2Mem::MemoryBridge& mem) {}
    virtual void OnRenderTab(DQB2Mem::MemoryBridge& mem) {}
    virtual void OnRenderHud(DQB2Mem::MemoryBridge& mem) {}
    virtual void LoadConfig(const nlohmann::json& j) {}
    virtual nlohmann::json SaveConfig() const { return nlohmann::json::object(); }

protected:
    bool m_enabled = false;
};

// Optional C ABI for external user-created .dll mods dropped into <DQB2>\mods\*.dll
struct ExternalModInfo {
    const char* id;
    const char* name;
    const char* author;
    const char* version;
    const char* description;
};

class ModManager {
public:
    static DQB2_COMPANION_API ModManager& Instance();

    DQB2_COMPANION_API void Initialize(const std::wstring& modsDir);
    DQB2_COMPANION_API void Shutdown();

    DQB2_COMPANION_API void Update(float dt);
    DQB2_COMPANION_API void Render(bool& menuOpen, bool& titlePanelMinimized, int& quickPanel);
    DQB2_COMPANION_API void PushToast(const std::string& title, const std::string& message, float durationSec = 6.0f);

    void SetInteractiveOverlayOpen(bool open) { m_interactiveOverlayOpen = open; }
    bool IsInteractiveOverlayOpen() const { return m_interactiveOverlayOpen; }
    DQB2_COMPANION_API bool WantsModalCursor() const;
    DQB2_COMPANION_API void CloseModalPopups();
    DQB2_COMPANION_API bool HasAnyWorldPopupOpen() const;
    DQB2_COMPANION_API bool HasNearbyTalkTarget() const;
    DQB2_COMPANION_API void DismissAllWorldPopups();

    // Customizable unused-in-DQB2 hotkeys & tight NPC interaction targeting
    int   GetVillagersHotkey() const { return m_villagersHotkey; }
    int   GetQuestsHotkey() const { return m_questsHotkey; }
    int   GetSkillTreeHotkey() const { return m_skillTreeHotkey; }
    DQB2_COMPANION_API void  SetVillagersHotkey(int vk);
    DQB2_COMPANION_API void  SetQuestsHotkey(int vk);
    DQB2_COMPANION_API void  SetSkillTreeHotkey(int vk);
    float GetNpcInteractRange() const { return m_npcInteractRange; }
    DQB2_COMPANION_API void  SetNpcInteractRange(float blocks);
    int   GetPromptBarAnchor() const { return m_promptBarAnchor; }
    float GetPromptBarOffsetX() const { return m_promptBarOffsetX; }
    float GetPromptBarOffsetY() const { return m_promptBarOffsetY; }
    DQB2_COMPANION_API void  SetPromptBarPosition(int anchor, float offsetX, float offsetY);
    DQB2_COMPANION_API void  RenderPromptBarPositionSettings();
    DQB2_COMPANION_API float ScoreNpcTarget(float px, float py, float pz, float nx, float ny, float nz, float& outDist) const;
    static DQB2_COMPANION_API const char* GetKeyName(int vk);
    DQB2_COMPANION_API void RenderHotkeyPickers();

    DQB2Mem::MemoryBridge& Memory() { return m_mem; }
    const std::vector<std::unique_ptr<IDQB2Mod>>& Mods() const { return m_mods; }
    IDQB2Mod* FindModById(const std::string& id) const {
        for (const auto& m : m_mods) {
            if (m && m->GetId() == id) return m.get();
        }
        return nullptr;
    }
    bool IsOnTitleScreen() const { return !m_mem.IsInGame(); }

    // Shared left-column HUD stacking coordinate so Life Sim & Quests never overlap each other or DQB2's UI
    void  SetLeftHudBottomY(float y) { if (y > m_leftHudBottomY) m_leftHudBottomY = y; }
    float GetLeftHudBottomY() const { return m_leftHudBottomY; }

    // Crash-safe atomic JSON persistence with automatic .bak recovery
    static DQB2_COMPANION_API bool WriteJsonAtomic(const std::wstring& path, const std::string& content);
    static DQB2_COMPANION_API bool ReadJsonWithBackup(const std::wstring& path, nlohmann::json& outJson);

    DQB2_COMPANION_API void SaveConfig();
    DQB2_COMPANION_API void LoadConfig();

private:
    friend struct ModManagerPlanProbe;
    ModManager() = default;
    void ScanModPackages();
    void ScanExternalMods();
    std::vector<ModResolution::Mod> BuildLoadSpecs(const std::map<std::string,bool>& desired) const;
    void ApplyDependencyPlan();
    std::vector<IDQB2Mod*> DisplayMods() const;
    bool RequestEnabled(const std::string& id,bool enabled,bool confirmed=false,bool allowFresh=false,bool remember=false,bool automatic=false);
    bool RequestedForUi(const IDQB2Mod& mod) const;
    void ActivateRememberedPersistent();
    void RenderPersistentConsent();
    void ClearPersistentConsent(){m_pendingPersistent.clear();m_backupConfirmed=false;m_allowFresh=false;}
    bool Requested(const IDQB2Mod& mod) const;
    std::string BlockReason(const std::string& id) const;
    void RenderTitleScreenModPanel(bool& titlePanelMinimized, bool& fullMenuOpen);
    void RenderFullManagerWindow(bool& menuOpen);
    void RenderQuickPanel(int& quickPanel, bool& fullMenuOpen);
    void RenderDiagnosticsTab();
    void RenderNearbyNpcActionPill();
    void RenderToasts();

    std::wstring m_modsDir;
    std::wstring m_configPath;
    DQB2Mem::MemoryBridge m_mem;
    std::vector<std::unique_ptr<IDQB2Mod>> m_mods;
    std::map<std::string,bool> m_requested;
    std::map<std::string,int> m_discoveryPriority;
    std::map<std::string,ModResolution::Block> m_blocked;
    std::string m_requestFeedback;
    std::string m_pendingPersistent;
    std::string m_persistentAccount;
    nlohmann::json m_persistentConsent=nlohmann::json::object();
    bool m_backupConfirmed=false,m_allowFresh=false;
    bool m_planDirty=false;
    std::vector<ToastNotification> m_toasts;
    float m_leftHudBottomY = 0.0f;
    bool m_interactiveOverlayOpen = false;
    int   m_villagersHotkey  = 'H'; // Default [H] (Households / Villagers â€” unused in DQB2 PC, never touches [V] camera!)
    int   m_questsHotkey     = 'J'; // Default [J] (Journal / Quests â€” unused in DQB2 PC!)
    int   m_skillTreeHotkey  = 'L'; // Default [L] (Level / Skill Tree â€” unused in DQB2 PC!)
    float m_npcInteractRange = 2.2f; // Tight NPC talk/quest/gift/title radius (blocks) so crowds never cross-target!
    int   m_promptBarAnchor  = 0;    // 0=Top-Center (default), 1=Top-Left, 2=Top-Right, 3=Bottom-Center, 4=Hidden
    float m_promptBarOffsetX = 0.0f;
    float m_promptBarOffsetY = 0.0f;
    float m_lastPlayerX      = 0.0f;
    float m_lastPlayerZ      = 0.0f;
    float m_playerFaceX      = 0.0f;
    float m_playerFaceZ      = 1.0f;
    bool  m_hasLastPlayerPos = false;
    bool  m_hasPlayerFacing  = false;
    bool  m_initialized = false;
};
