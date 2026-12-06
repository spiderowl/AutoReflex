// AutoReflex - EvalTickCache
// Per-evaluation-tick caches for mouse position, WorldToScreen, and buff reads.

#pragma once

#include "plugin_sdk/PluginSDK.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace AutoReflex {
namespace Core {

class EvalTickCache {
public:
    void BeginTick(
        const PluginSDK::Context& pluginContext,
        const PluginSDK::Snapshot& gameSnapshot)
    {
        playerHasGracePeriod_ = false;
        cursorByEntityId_.clear();
        buffsByComponentAddr_.clear();

        mouse_ = ImGui::GetMousePos();

        if (const auto* buffs = GetOrLoadBuffs(pluginContext, gameSnapshot.Player.Components.Buffs)) {
            playerHasGracePeriod_ =
                std::ranges::find(*buffs, "grace_period", &PluginSDK::Buff::Name) != buffs->end();
        }

        playerVitals_ = gameSnapshot.Vitals;
        playerVitalsReady_ = gameSnapshot.Vitals.IsValid;
    }

    int PlayerHPPercent() const { return playerVitalsReady_ ? playerVitals_.HPPercent : 100; }
    int PlayerESPercent() const { return playerVitalsReady_ ? playerVitals_.ESPercent : 100; }
    int PlayerMPPercent() const { return playerVitalsReady_ ? playerVitals_.MPPercent : 100; }
    int PlayerCurrentHP() const { return playerVitalsReady_ ? playerVitals_.CurrentHP : 0; }
    int PlayerMaxHP() const { return playerVitalsReady_ ? playerVitals_.MaxHP : 0; }
    int PlayerCurrentES() const { return playerVitalsReady_ ? playerVitals_.CurrentES : 0; }
    int PlayerMaxES() const { return playerVitalsReady_ ? playerVitals_.MaxES : 0; }
    int PlayerCurrentMP() const { return playerVitalsReady_ ? playerVitals_.CurrentMP : 0; }
    int PlayerMaxMP() const { return playerVitalsReady_ ? playerVitals_.MaxMP : 0; }

    bool PlayerHasGracePeriod() const { return playerHasGracePeriod_; }

    void GetOrComputeCursorDistance(
        const PluginSDK::Context& pluginContext,
        const PluginSDK::Entity& entity,
        bool needPx,
        double& outDistSq,
        double& outDistPx) const
    {
        auto [entry, inserted] = cursorByEntityId_.try_emplace(entity.Id);
        auto& distance = entry->second;
        if (inserted) {
            float screenX = 0.f;
            float screenY = 0.f;
            if (pluginContext.Render.WorldToScreen(
                    entity.WorldX, entity.WorldY, entity.WorldZ, screenX, screenY)) {
                const float deltaX = screenX - mouse_.x;
                const float deltaY = screenY - mouse_.y;
                distance.squared = static_cast<double>(deltaX * deltaX + deltaY * deltaY);
                distance.pixels = -1.0; // Calculate pixels only when a rule asks for them.
            }
        }

        if (needPx && distance.pixels < 0.0) distance.pixels = std::sqrt(distance.squared);
        outDistSq = distance.squared;
        outDistPx = needPx ? distance.pixels : 0.0;
    }

    const std::vector<PluginSDK::Buff>* GetOrLoadBuffs(
        const PluginSDK::Context& pluginContext,
        uintptr_t buffsComponentAddress) const
    {
        if (buffsComponentAddress == 0) return nullptr;

        const auto existing = buffsByComponentAddr_.find(buffsComponentAddress);
        if (existing != buffsByComponentAddr_.end()) {
            return &existing->second;
        }

        auto inserted = buffsByComponentAddr_.emplace(
            buffsComponentAddress,
            pluginContext.Components.EnumerateBuffs(buffsComponentAddress));
        return &inserted.first->second;
    }

private:
    struct CursorDistance {
        double squared = 1.0e18;
        double pixels = 1.0e9;
    };

    ImVec2 mouse_{};

    bool playerHasGracePeriod_ = false;

    bool playerVitalsReady_ = false;
    PluginSDK::Vitals playerVitals_{};

    mutable std::unordered_map<uint32_t, CursorDistance> cursorByEntityId_;
    mutable std::unordered_map<uintptr_t, std::vector<PluginSDK::Buff>> buffsByComponentAddr_;
};

inline thread_local const EvalTickCache* g_ActiveEvalTickCache = nullptr;

class EvalTickCacheScope {
public:
    explicit EvalTickCacheScope(const EvalTickCache& cache) { g_ActiveEvalTickCache = &cache; }
    ~EvalTickCacheScope() { g_ActiveEvalTickCache = nullptr; }

    EvalTickCacheScope(const EvalTickCacheScope&) = delete;
    EvalTickCacheScope& operator=(const EvalTickCacheScope&) = delete;
};

} // namespace Core
} // namespace AutoReflex
