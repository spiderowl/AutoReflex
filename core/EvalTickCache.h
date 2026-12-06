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

namespace AutoReflex::Core {

class EvalTickCache {
public:
    // Start each evaluation tick with the context and snapshot used by its rules.
    void BeginTick(
        const PluginSDK::Context& pluginContext,
        const PluginSDK::Snapshot& gameSnapshot)
    {
        context_ = &pluginContext;
        cursorByEntityId_.clear();
        buffsByComponentAddr_.clear();

        mouse_ = ImGui::GetMousePos();

        const auto* buffs = GetOrLoadBuffs(gameSnapshot.Player.Components.Buffs);
        playerHasGracePeriod_ = buffs &&
            std::ranges::find(*buffs, "grace_period", &PluginSDK::Buff::Name) != buffs->end();
        playerVitals_ = gameSnapshot.Vitals.IsValid ? gameSnapshot.Vitals : PluginSDK::Vitals{};
        if (!playerVitals_.IsValid) {
            playerVitals_.HPPercent = playerVitals_.ESPercent = playerVitals_.MPPercent = 100;
        }
    }

    const PluginSDK::Vitals& PlayerVitals() const { return playerVitals_; }
    bool PlayerHasGracePeriod() const { return playerHasGracePeriod_; }

    void GetOrComputeCursorDistance(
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
            if (context_->Render.WorldToScreen(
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
        uintptr_t buffsComponentAddress,
        bool preferAggregated = false) const
    {
        if (buffsComponentAddress == 0) return nullptr;

        auto [entry, inserted] = buffsByComponentAddr_.try_emplace(buffsComponentAddress);
        auto& buffs = entry->second;
        if (inserted) {
            const auto& components = context_->Components;
            if (preferAggregated) buffs = components.EnumerateAggregatedBuffs(buffsComponentAddress);
            if (buffs.empty()) buffs = components.EnumerateBuffs(buffsComponentAddress);
        }
        return &buffs;
    }

private:
    struct CursorDistance {
        double squared = 1.0e18;
        double pixels = 1.0e9;
    };

    const PluginSDK::Context* context_ = nullptr;
    ImVec2 mouse_{};

    bool playerHasGracePeriod_ = false;

    PluginSDK::Vitals playerVitals_{};

    mutable std::unordered_map<uint32_t, CursorDistance> cursorByEntityId_;
    mutable std::unordered_map<uintptr_t, std::vector<PluginSDK::Buff>> buffsByComponentAddr_;
};

} // namespace AutoReflex::Core
