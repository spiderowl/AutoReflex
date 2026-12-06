// AutoReflex - RuleManager.cpp

#include "RuleManager.h"
#include "MonsterCandidateSelection.h"
#include "../scripting/ScriptEngine.h"
#include "../storage/RuleStore.h"

#include <chrono>
#include <algorithm>

namespace AutoReflex { namespace Rules {

RuleManager::RuleManager() = default;
RuleManager::~RuleManager() = default;

void RuleManager::LoadAndCompileRulesFromStore(Storage::RuleStore& ruleStore)
{
    ruleStore.LoadAllRulesFromDisk(m_Rules);
    for (auto& rule : m_Rules) {
        CompileRuleExpression(rule);
    }
}

void RuleManager::SortRulesByEvaluationOrder()
{
    std::stable_sort(m_Rules.begin(), m_Rules.end(),
        [](const Rule& a, const Rule& b) { return a.Order < b.Order; });
}

void RuleManager::CompileRuleExpression(Rule& rule)
{
    rule.CompileError.clear();
    rule.CompiledExpr.reset();
    rule.Root = (rule.ScriptBody.find("friendlyMonsterCount") != std::string::npos)
        ? RuleRoot::Friendly
        : RuleRoot::Hostile;
    rule.UsesMonsterScan =
        rule.ScriptBody.find("monsterCount") != std::string::npos
        || rule.ScriptBody.find("friendlyMonsterCount") != std::string::npos;

    const std::string& expr = rule.ScriptBody;
    if (expr.empty()) {
        rule.CompileError = "Expression is empty";
        return;
    }

    rule.CompiledExpr = std::make_unique<CompiledExpression>();
    if (!rule.CompiledExpr->CompileExpressionString(expr, rule.CompileError)) {
        rule.CompiledExpr.reset();
        return;
    }
}

void RuleManager::EvaluateRulesAgainstSnapshotUntilFirstFire(
    const PluginSDK::Context& pluginContext,
    const PluginSDK::Snapshot& gameSnapshot,
    Core::EvalTickCache& tickCache,
    Core::AnimationLock& animationLock,
    const std::function<void(const Rule&)>& onRuleFired)
{
    const Core::EvalTickCacheScope tickCacheScope(tickCache);

    const auto now = std::chrono::steady_clock::now();
    const auto isReady = [now](const Rule& rule) {
        if (!rule.Enabled || !rule.CompiledExpr || !rule.CompiledExpr->HasCompiledExpression()) {
            return false;
        }
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - rule.LastFired).count();
        return elapsedMs >= static_cast<long long>(rule.CooldownSec * 1000.0f);
    };

    static constexpr size_t kMaxCandidates = 100;
    static thread_local std::vector<const PluginSDK::Entity*> hostileMonsters;
    static thread_local std::vector<const PluginSDK::Entity*> friendlyMonsters;
    bool candidatesBuilt = false;
    bool firedAny = false;
    for (Rule& rule : m_Rules) {
        if (firedAny) {
            rule.LastEvalResult = false;
            continue;
        }
        if (!isReady(rule)) continue;

        bool fired = false;
        if (!rule.UsesMonsterScan) {
            fired = rule.CompiledExpr->EvaluatePlayerCondition(pluginContext);
        } else {
            if (!candidatesBuilt) {
                bool needHostile = false;
                bool needFriendly = false;
                for (const Rule& candidateRule : m_Rules) {
                    if (!candidateRule.UsesMonsterScan || !isReady(candidateRule)) continue;
                    if (candidateRule.Root == RuleRoot::Friendly) needFriendly = true;
                    else needHostile = true;
                    if (needHostile && needFriendly) break;
                }
                BuildClosestMonsterCandidateListsForSnapshot(gameSnapshot, kMaxCandidates,
                    needHostile, needFriendly, hostileMonsters, friendlyMonsters);
                candidatesBuilt = true;
            }

            const auto& scanSet = rule.Root == RuleRoot::Friendly ? friendlyMonsters : hostileMonsters;
            if (scanSet.empty()) continue;

            for (const auto* entity : scanSet) {
                if (rule.CompiledExpr->EvaluateExpressionAgainstEntity(pluginContext, *entity)) {
                    fired = true;
                    break;
                }
            }
        }

        rule.LastEvalResult = fired;
        if (fired && onRuleFired) {
            onRuleFired(rule);
            rule.LastFired = now;
            rule.EverFired = true;
            animationLock.Engage(rule.WaitAfterPressMs);
            firedAny = true;
        }
    }
}

}} // namespace AutoReflex::Rules
