// AutoReflex - POEFixer Plugin



#pragma once



#include "plugin_sdk/PluginSDK.h"



#include <memory>

#include <chrono>



#include "rules/RuleManager.h"

#include "storage/RuleStore.h"

#include "storage/SettingsStore.h"


#include "core/EvalTickCache.h"



namespace AutoReflex { namespace UI      { class SettingsPanel; } }

namespace AutoReflex { namespace Storage { class SettingsStore; } }



class AutoReflexPlugin : public PluginSDK::Plugin {

    friend class AutoReflex::UI::SettingsPanel;

    friend class AutoReflex::Storage::SettingsStore;



public:

    const char* GetName() const override { return "AutoReflex"; }



    void OnEnable(bool isGameAttached) override;



    void OnDisable() override;



    void DrawSettings() override;



    void DrawUI() override;



    void SaveSettings() override;



    bool WantsOverlay() const override { return true; }



    const char* GetLastExecutionGateReason() const { return m_LastExecutionGateReason; }



private:

    bool BindImGui() const;
    const char* GetInputBlockReason() const;
    const char* TryPressKey(uint16_t key) const;

    void LoadSettings();

    void ConfigureBuffsDebugDumpPaths();

    void SubscribeToHostEvents();

    void UnsubscribeFromHostEvents();



    std::unique_ptr<AutoReflex::Rules::RuleManager>     m_RuleManager;

    std::unique_ptr<AutoReflex::Storage::RuleStore>     m_RuleStore;

    std::unique_ptr<AutoReflex::Storage::SettingsStore> m_SettingsStore;


    AutoReflex::Core::EvalTickCache                      m_EvalTickCache;



    PluginSDK::EventsService::Token m_AreaChangeToken{};

    PluginSDK::EventsService::Token m_GameDetachedToken{};



    const char*                           m_LastTestFireResult  = nullptr;

    bool                                  m_ShowGateReason      = false;





    int m_SelectedRuleIndex = -1;



    const char* m_LastExecutionGateReason = "Idle";

};


