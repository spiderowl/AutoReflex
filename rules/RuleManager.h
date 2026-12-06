// AutoReflex - RuleManager.h

#pragma once

#include "Rule.h"


#include <chrono>
#include <vector>
#include <functional>
#include <string>
#include <memory>

#include "plugin_sdk/PluginSDK.h"

namespace AutoReflex { namespace Storage { class RuleStore; }}

namespace AutoReflex {
namespace Rules {

enum class ReadyRuleScope { None, Player, Monster };

class RuleManager {
public:
    RuleManager();
    ~RuleManager();

    void LoadAndCompileRulesFromStore(Storage::RuleStore& ruleStore, std::vector<std::string>& errors);

    void CompileRuleExpression(Rule& rule);

    ReadyRuleScope GetReadyRuleScope(std::chrono::steady_clock::time_point evaluationTime) const;
    bool IsAnimationLocked() const { return std::chrono::steady_clock::now() < m_AnimationLockUntil; }
    void ResetAnimationLock() { m_AnimationLockUntil = {}; }

    void EvaluateRulesAgainstSnapshotUntilFirstFire(
        const PluginSDK::Snapshot& gameSnapshot,
        std::chrono::steady_clock::time_point evaluationTime,
        const Core::EvalTickCache& tickCache,
        const std::function<bool(const Rule&)>& tryFireRule);

    void SortRulesByEvaluationOrder();

    std::vector<Rule>& GetRules() { return m_Rules; }
    const std::vector<Rule>& GetRules() const { return m_Rules; }

private:
    std::vector<Rule> m_Rules;
    std::chrono::steady_clock::time_point m_AnimationLockUntil{};
};

} // namespace Rules
} // namespace AutoReflex
