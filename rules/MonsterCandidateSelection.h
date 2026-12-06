// AutoReflex - MonsterCandidateSelection.h

#pragma once

#include "plugin_sdk/PluginSDK.h"

#include <cstddef>
#include <vector>

namespace AutoReflex::Rules {

void BuildClosestMonsterCandidateListsForSnapshot(
    const PluginSDK::Snapshot& gameSnapshot,
    std::size_t maximumCandidateCount,
    bool buildHostileCandidates,
    bool buildFriendlyCandidates,
    std::vector<const PluginSDK::Entity*>& outHostileMonsterCandidates,
    std::vector<const PluginSDK::Entity*>& outFriendlyMonsterCandidates);

} // namespace AutoReflex::Rules
