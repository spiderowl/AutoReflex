// AutoReflex - RuleManager.cpp

#include "RuleManager.h"
#include "../game/KeySender.h"
#include "../storage/RuleStore.h"

#include <algorithm>
#include <chrono>

namespace AutoReflex::Rules {
namespace {

bool IsRuleReady(const Rule& rule, std::chrono::steady_clock::time_point now)
{
    if (!rule.Enabled || !Game::IsBoundKey(rule.Key) ||
        !rule.CompiledExpr || !rule.CompiledExpr->HasCompiledExpression()) {
        return false;
    }
    const auto elapsedSeconds = std::chrono::duration<double>(now - rule.LastFired).count();
    return elapsedSeconds >= rule.CooldownSec;
}

void BuildMonsterCandidateListsForSnapshot(
    const PluginSDK::Snapshot& snapshot, bool needHostile, bool needFriendly,
    std::vector<const PluginSDK::Entity*>& hostile, std::vector<const PluginSDK::Entity*>& friendly)
{
    hostile.clear();
    friendly.clear();
    for (const auto& entity : snapshot.Entities) {
        if (entity.EntityType != PluginSDK::EntityType::Monster || !entity.IsValid ||
            entity.CurrentHP <= 0 || entity.IsSleeping) continue;
        if (entity.Zone != PluginSDK::NearbyZone::InnerCircle &&
            entity.Zone != PluginSDK::NearbyZone::OuterCircle) continue;

        if (needHostile && entity.Reaction == 0) hostile.push_back(&entity);
        if (needFriendly && entity.Reaction == 2) friendly.push_back(&entity);
    }
}

} // namespace

RuleManager::RuleManager() = default;
RuleManager::~RuleManager() = default;

void RuleManager::LoadAndCompileRulesFromStore(Storage::RuleStore& ruleStore, std::vector<std::string>& errors)
{
    std::vector<Rule> loaded;
    if (!ruleStore.LoadAllRulesFromDisk(loaded, errors)) return;
    for (auto& rule : loaded) {
        CompileRuleExpression(rule);
    }
    m_Rules.swap(loaded);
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
    if (rule.ScriptBody.empty()) {
        rule.CompileError = "Expression is empty";
        return;
    }

    auto compiled = std::make_unique<CompiledExpression>();
    if (compiled->CompileExpressionString(rule.ScriptBody, rule.CompileError)) {
        rule.CompiledExpr = std::move(compiled);
    }
}

ReadyRuleScope RuleManager::GetReadyRuleScope(std::chrono::steady_clock::time_point evaluationTime) const
{
    auto scope = ReadyRuleScope::None;
    for (const Rule& rule : m_Rules) {
        if (!IsRuleReady(rule, evaluationTime)) continue;
        if (rule.CompiledExpr->NeedsHostileMonsters() || rule.CompiledExpr->NeedsFriendlyMonsters()) {
            return ReadyRuleScope::Monster;
        }
        scope = ReadyRuleScope::Player;
    }
    return scope;
}

void RuleManager::EvaluateRulesAgainstSnapshotUntilFirstFire(
    const PluginSDK::Snapshot& gameSnapshot,
    std::chrono::steady_clock::time_point evaluationTime,
    const Core::EvalTickCache& tickCache,
    const std::function<bool(const Rule&)>& tryFireRule)
{
    static thread_local std::vector<const PluginSDK::Entity*> hostileMonsters;
    static thread_local std::vector<const PluginSDK::Entity*> friendlyMonsters;
    bool candidatesBuilt = false;
    bool firedAny = false;
    for (Rule& rule : m_Rules) {
        if (firedAny) {
            rule.LastEvalResult = false;
            continue;
        }
        if (!IsRuleReady(rule, evaluationTime)) continue;

        const auto& expression = *rule.CompiledExpr;
        const bool scansMonsters = expression.NeedsHostileMonsters() || expression.NeedsFriendlyMonsters();
        if (scansMonsters && !candidatesBuilt) {
            bool needHostile = false;
            bool needFriendly = false;
            for (const Rule& candidateRule : m_Rules) {
                if (!IsRuleReady(candidateRule, evaluationTime)) continue;
                needHostile |= candidateRule.CompiledExpr->NeedsHostileMonsters();
                needFriendly |= candidateRule.CompiledExpr->NeedsFriendlyMonsters();
                if (needHostile && needFriendly) break;
            }
            BuildMonsterCandidateListsForSnapshot(
                gameSnapshot, needHostile, needFriendly, hostileMonsters, friendlyMonsters);
            candidatesBuilt = true;
        }

        rule.LastEvalResult = scansMonsters
            ? expression.Evaluate(tickCache, hostileMonsters, friendlyMonsters)
            : expression.Evaluate(tickCache);
        if (rule.LastEvalResult && tryFireRule && tryFireRule(rule)) {
            rule.LastFired = std::chrono::steady_clock::now();
            rule.EverFired = true;
            if (rule.WaitAfterPressMs > 0.0f) {
                const auto deadline = rule.LastFired +
                    std::chrono::milliseconds(static_cast<int>(rule.WaitAfterPressMs));
                m_AnimationLockUntil = std::max(m_AnimationLockUntil, deadline);
            }
            firedAny = true;
        }
    }
}

} // namespace AutoReflex::Rules
