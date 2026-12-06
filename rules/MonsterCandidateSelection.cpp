// AutoReflex - MonsterCandidateSelection.cpp

#include "MonsterCandidateSelection.h"

#include <algorithm>
#include <utility>

namespace AutoReflex::Rules {

namespace {

using ScoredCandidates = std::vector<std::pair<float, const PluginSDK::Entity*>>;

void CopyUpToClosestEntitiesFromScoredList(
    ScoredCandidates& scoredEntitiesByDistanceSquared,
    std::vector<const PluginSDK::Entity*>& outCandidateEntities,
    std::size_t maximumCandidateCount)
{
    outCandidateEntities.clear();
    if (scoredEntitiesByDistanceSquared.empty()) return;

    const std::size_t candidateCountToTake =
        std::min(maximumCandidateCount, scoredEntitiesByDistanceSquared.size());

    if (candidateCountToTake < scoredEntitiesByDistanceSquared.size()) {
        std::nth_element(
            scoredEntitiesByDistanceSquared.begin(),
            scoredEntitiesByDistanceSquared.begin() + candidateCountToTake,
            scoredEntitiesByDistanceSquared.end(),
            [](const auto& left, const auto& right) { return left.first < right.first; });
    }

    outCandidateEntities.reserve(candidateCountToTake);
    for (std::size_t candidateIndex = 0; candidateIndex < candidateCountToTake; ++candidateIndex) {
        outCandidateEntities.push_back(scoredEntitiesByDistanceSquared[candidateIndex].second);
    }
}

} // namespace

void BuildClosestMonsterCandidateListsForSnapshot(
    const PluginSDK::Snapshot& gameSnapshot,
    std::size_t maximumCandidateCount,
    bool buildHostileCandidates,
    bool buildFriendlyCandidates,
    std::vector<const PluginSDK::Entity*>& outHostileMonsterCandidates,
    std::vector<const PluginSDK::Entity*>& outFriendlyMonsterCandidates)
{
    if (!buildHostileCandidates) outHostileMonsterCandidates.clear();
    if (!buildFriendlyCandidates) outFriendlyMonsterCandidates.clear();
    if (!buildHostileCandidates && !buildFriendlyCandidates) return;
    static thread_local ScoredCandidates hostileScoredCandidatesByDistanceSquared;
    static thread_local ScoredCandidates friendlyScoredCandidatesByDistanceSquared;

    hostileScoredCandidatesByDistanceSquared.clear();
    friendlyScoredCandidatesByDistanceSquared.clear();

    const auto& entities = gameSnapshot.Entities;
    const float playerGridPositionX = gameSnapshot.Player.GridPositionX;
    const float playerGridPositionY = gameSnapshot.Player.GridPositionY;

    for (const auto& entity : entities) {
        if (entity.EntityType != PluginSDK::EntityType::Monster) continue;
        if (!entity.IsValid) continue;
        if (entity.CurrentHP <= 0) continue;
        if (entity.IsSleeping) continue;
        if (!(entity.Zone == PluginSDK::NearbyZone::InnerCircle
           || entity.Zone == PluginSDK::NearbyZone::OuterCircle)) {
            continue;
        }

        const float gridDeltaX = entity.GridPositionX - playerGridPositionX;
        const float gridDeltaY = entity.GridPositionY - playerGridPositionY;
        const float gridDistanceSquared = gridDeltaX * gridDeltaX + gridDeltaY * gridDeltaY;

        if (entity.Reaction == 0) {
            if (buildHostileCandidates) {
                hostileScoredCandidatesByDistanceSquared.emplace_back(gridDistanceSquared, &entity);
            }
        } else if (entity.Reaction == 2) {
            if (buildFriendlyCandidates) {
                friendlyScoredCandidatesByDistanceSquared.emplace_back(gridDistanceSquared, &entity);
            }
        }
    }

    if (buildHostileCandidates) {
        CopyUpToClosestEntitiesFromScoredList(
            hostileScoredCandidatesByDistanceSquared,
            outHostileMonsterCandidates,
            maximumCandidateCount);
    }
    if (buildFriendlyCandidates) {
        CopyUpToClosestEntitiesFromScoredList(
            friendlyScoredCandidatesByDistanceSquared,
            outFriendlyMonsterCandidates,
            maximumCandidateCount);
    }
}

} // namespace AutoReflex::Rules
