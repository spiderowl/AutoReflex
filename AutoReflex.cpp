// AutoReflex - POEFixer Plugin
// Lifecycle + DrawUI orchestration.

#include "AutoReflex.h"
#include "game/KeySender.h"
#include "rules/RuleManager.h"
#include "storage/RuleStore.h"
#include "storage/SettingsStore.h"
#include "scripting/ScriptEngine.h"
#include "ui/SettingsPanel.h"

#include <imgui/imgui.h>
#include <chrono>
#include <filesystem>

namespace {

const char* GetSnapshotBlockReason(const PluginSDK::Snapshot& snapshot)
{
    if (snapshot.IsTown) return "In town";
    if (snapshot.IsHideout) return "In hideout";
    if (snapshot.IsPaused) return "Game paused";
    if (snapshot.IsSkillTreeVisible) return "Skill tree open";
    if (snapshot.Vitals.HPPercent <= 0) return "Player dead";
    return nullptr;
}

} // namespace

bool AutoReflexPlugin::BindImGui() const {
    auto* context = static_cast<ImGuiContext*>(ctx()->ImGuiContext);
    if (!context) return false;

    ImGui::SetCurrentContext(context);
    return true;
}

void AutoReflexPlugin::ConfigureBuffsDebugDumpPaths() {
    try {
        const std::filesystem::path pluginConfigDirectoryPath = DirectoryPath() / "config";
        std::filesystem::create_directories(pluginConfigDirectoryPath);

        ScriptEngine::SetBuffsDumpPath(
            (pluginConfigDirectoryPath / "AutoReflex_BuffsDump.txt").string());
        ScriptEngine::SetBuffsDumpEnabled(
            std::filesystem::exists(pluginConfigDirectoryPath / "enable_buffs_dump.txt"));
    } catch (...) {
    }
}

void AutoReflexPlugin::SubscribeToHostEvents() {
    auto& events = const_cast<PluginSDK::EventsService&>(ctx()->Events);

    m_AreaChangeToken = events.OnAreaChange([this]() {
        if (m_RuleManager) m_RuleManager->ResetAnimationLock();
        m_LastExecutionGateReason = "Area change";
    });

    m_GameDetachedToken = events.OnGameDetached([this]() {
        SaveSettings();
        m_LastExecutionGateReason = "Game detached";
    });
}

void AutoReflexPlugin::UnsubscribeFromHostEvents() {
    auto& events = const_cast<PluginSDK::EventsService&>(ctx()->Events);
    if (m_AreaChangeToken.Valid()) events.Unsubscribe(m_AreaChangeToken);
    if (m_GameDetachedToken.Valid()) events.Unsubscribe(m_GameDetachedToken);
    m_AreaChangeToken = {};
    m_GameDetachedToken = {};
}

void AutoReflexPlugin::OnEnable(bool /*isGameAttached*/) {
    if (!HostCompatible()) return;
    BindImGui();

    ConfigureBuffsDebugDumpPaths();
    SubscribeToHostEvents();

    if (!m_RuleManager) {
        m_RuleManager = std::make_unique<AutoReflex::Rules::RuleManager>();
    }

    if (!m_RuleStore) {
        m_RuleStore = std::make_unique<AutoReflex::Storage::RuleStore>(
            DirectoryPath() / "rules");
    }

    if (!m_SettingsStore) {
        m_SettingsStore = std::make_unique<AutoReflex::Storage::SettingsStore>(this);
    }

    LoadSettings();
}

void AutoReflexPlugin::OnDisable() {
    m_LastTestFireResult = nullptr;
    UnsubscribeFromHostEvents();
    SaveSettings();
}

void AutoReflexPlugin::DrawSettings() {
    if (!BindImGui()) return;
    AutoReflex::UI::SettingsPanel::Draw(this);
}

const char* AutoReflexPlugin::GetInputBlockReason() const {
    if (!HostCompatible()) return "SDK incompatible";
    const auto& game = ctx()->Game;
    if (!game.IsAttached()) return "Not attached";
    if (!game.IsInGame()) return "Not in game";
    if (!game.IsForeground()) return "Game not foreground";
    if (game.IsHostAutomationActive()) return "Host automation active";
    return nullptr;
}

const char* AutoReflexPlugin::TryPressKey(uint16_t key) const {
    if (const char* reason = GetInputBlockReason()) return reason;
    if (!AutoReflex::Game::PressKey(key)) return "Input not accepted";
    return nullptr;
}

void AutoReflexPlugin::DrawUI() {
    if (const char* reason = GetInputBlockReason()) {
        m_LastExecutionGateReason = reason;
        return;
    }

    const PluginSDK::Context& hostContext = *ctx();
    if (m_RuleManager && m_RuleManager->IsAnimationLocked()) {
        m_LastExecutionGateReason = "Animation wait";
        return;
    }

    using AutoReflex::Rules::ReadyRuleScope;
    const auto evaluationTime = std::chrono::steady_clock::now();
    const auto readyScope = m_RuleManager
        ? m_RuleManager->GetReadyRuleScope(evaluationTime)
        : ReadyRuleScope::None;
    if (!m_ShowGateReason && readyScope == ReadyRuleScope::None) {
        m_LastExecutionGateReason = "No ready rules";
        return;
    }

    if (!BindImGui()) {
        m_LastExecutionGateReason = "Overlay context unavailable";
        return;
    }

    const auto entityType = readyScope == ReadyRuleScope::Monster
        ? PluginSDK::EntityType::Monster
        : PluginSDK::EntityType::Player;
    const PluginSDK::Snapshot snapshot = hostContext.Game.GetSnapshot(entityType);
    if (const char* blockReason = GetSnapshotBlockReason(snapshot)) {
        m_LastExecutionGateReason = blockReason;
        return;
    }

    m_EvalTickCache.BeginTick(hostContext, snapshot);
    if (m_EvalTickCache.PlayerHasGracePeriod()) {
        m_LastExecutionGateReason = "Grace period";
        return;
    }

    m_LastExecutionGateReason = "Active";
    if (readyScope != ReadyRuleScope::None) {
        m_RuleManager->EvaluateRulesAgainstSnapshotUntilFirstFire(
            snapshot,
            evaluationTime,
            m_EvalTickCache,
            [this](const AutoReflex::Rules::Rule& rule) {
                if (const char* reason = TryPressKey(rule.Key)) {
                    m_LastExecutionGateReason = reason;
                    return false;
                }
                m_LastExecutionGateReason = "Active";
                return true;
            });
    }
}

void AutoReflexPlugin::SaveSettings() {
    if (m_SettingsStore) m_SettingsStore->SaveSettingsToDisk();

    if (m_RuleStore && m_RuleManager) {
        for (auto& rule : m_RuleManager->GetRules()) {
            m_RuleStore->SaveRule(rule);
        }
    }
}

void AutoReflexPlugin::LoadSettings() {
    if (m_SettingsStore) m_SettingsStore->LoadSettingsFromDisk();

    if (m_RuleStore && m_RuleManager) {
        std::vector<std::string> errors;
        m_RuleManager->LoadAndCompileRulesFromStore(*m_RuleStore, errors);
        for (const auto& error : errors) ctx()->Log.Warn(error.c_str());
    }
}

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new AutoReflexPlugin();
}

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* plugin) {
    delete plugin;
}

POEFIXER_PLUGIN_INFO(
    "AutoReflex",
    "AutoReflex",
    "1.0.0",
    "spiderowl",
    "Configurable keypress rules based on player vitals, buffs, and nearby monsters.")
