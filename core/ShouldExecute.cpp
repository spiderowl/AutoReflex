#include "ShouldExecute.h"

namespace AutoReflex {

const char* GetSnapshotBlockReason(const PluginSDK::Snapshot& snapshot)
{
    if (snapshot.IsTown) return "In town";
    if (snapshot.IsHideout) return "In hideout";
    if (snapshot.IsPaused) return "Game paused";
    if (snapshot.IsSkillTreeVisible) return "Skill tree open";
    if (snapshot.Vitals.HPPercent <= 0) return "Player dead";
    return nullptr;
}

} // namespace AutoReflex
