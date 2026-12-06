// AutoReflex - ScriptEngine.cpp

#include "ScriptEngine.h"
#include "../core/EvalTickCache.h"
#include "../game/MonsterHelpers.h"
#include "ScriptEngineDslPreprocessor.h"
#include "ScriptEngineBuffsDebug.h"

#include "exprtk.hpp"

#include <imgui/imgui.h>

#include <string>
#include <algorithm>

using symbol_table_t = exprtk::symbol_table<double>;
using expression_t   = exprtk::expression<double>;
using parser_t       = exprtk::parser<double>;

CompiledExpression::CompiledExpression()
    : symbolTable_(std::make_unique<symbol_table_t>())
{
    symbolTable_->add_variable("e_Id",            e_Id);
    symbolTable_->add_variable("e_IsValid",       e_IsValid);
    symbolTable_->add_variable("e_Rarity",        e_Rarity);
    symbolTable_->add_variable("e_EntityState",   e_EntityState);
    symbolTable_->add_variable("e_GridPositionX", e_GridPositionX);
    symbolTable_->add_variable("e_GridPositionY", e_GridPositionY);
    symbolTable_->add_variable("e_WorldX",        e_WorldX);
    symbolTable_->add_variable("e_WorldY",        e_WorldY);
    symbolTable_->add_variable("e_WorldZ",        e_WorldZ);
    symbolTable_->add_variable("e_CurrentHP",     e_CurrentHP);
    symbolTable_->add_variable("e_MaxHP",         e_MaxHP);
    symbolTable_->add_variable("e_CurrentES",     e_CurrentES);
    symbolTable_->add_variable("e_MaxES",         e_MaxES);
    symbolTable_->add_variable("e_IsSleeping",    e_IsSleeping);
    symbolTable_->add_variable("e_CursorDistPx",  e_CursorDistPx);
    symbolTable_->add_variable("e_CursorDistSq",  e_CursorDistSq);
    symbolTable_->add_variable("e_Reaction",      e_Reaction);

    symbolTable_->add_variable("p_HPPercent",  p_HPPercent);
    symbolTable_->add_variable("p_ESPercent",  p_ESPercent);
    symbolTable_->add_variable("p_MPPercent",  p_MPPercent);
    symbolTable_->add_variable("p_CurrentHP", p_CurrentHP);
    symbolTable_->add_variable("p_MaxHP",     p_MaxHP);
    symbolTable_->add_variable("p_CurrentES", p_CurrentES);
    symbolTable_->add_variable("p_MaxES",     p_MaxES);
    symbolTable_->add_variable("p_CurrentMP", p_CurrentMP);
    symbolTable_->add_variable("p_MaxMP",     p_MaxMP);

    symbolTable_->add_constants();
}

CompiledExpression::~CompiledExpression() = default;

namespace {

thread_local const CompiledExpression* tl_expr = nullptr;

class ActiveExpression {
public:
    explicit ActiveExpression(const CompiledExpression* expression) : previous_(tl_expr) { tl_expr = expression; }
    ~ActiveExpression() { tl_expr = previous_; }

private:
    const CompiledExpression* previous_;
};

double HasBuffIdxThunk(double idx) {
    if (!tl_expr) return 0.0;
    return tl_expr->HasBuffIdx(static_cast<int>(idx)) ? 1.0 : 0.0;
}
double HasBuffValueIdxThunk(double idx) {
    if (!tl_expr) return 0.0;
    return tl_expr->HasBuffValueIdx(static_cast<int>(idx));
}
double BuffValueEqualsIdxThunk(double idx, double value) {
    if (!tl_expr) return 0.0;
    return tl_expr->BuffValueEqualsIdx(static_cast<int>(idx), value) ? 1.0 : 0.0;
}
double PathContainsIdxThunk(double idx) {
    if (!tl_expr) return 0.0;
    return tl_expr->PathContainsIdx(static_cast<int>(idx)) ? 1.0 : 0.0;
}

inline char AsciiToLower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
}

void LowerAsciiInPlace(std::string& s) {
    for (char& c : s) c = AsciiToLower(c);
}

} // anonymous namespace

double CompiledExpression::CursorInRangeThunk(double radius)
{
    return tl_expr && radius >= 0.0 && radius < 1.0e9 &&
        tl_expr->CursorDistanceSquared() <= radius * radius;
}

double CompiledExpression::CountMonstersThunk(double index)
{
    if (!tl_expr || tl_expr->evaluatingQuery_ ||
        !(index >= 0 && index < static_cast<double>(tl_expr->monsterQueries_.size()))) return 0.0;
    return tl_expr->CountMonsters(static_cast<size_t>(index));
}

void ScriptEngine::SetBuffsDumpPath(const std::string& path)
{
    AutoReflex::Scripting::Internal::SetBuffsDebugDumpFilePath(path);
}

void ScriptEngine::SetBuffsDumpEnabled(bool enabled)
{
    AutoReflex::Scripting::Internal::SetBuffsDebugDumpEnabled(enabled);
}

void CompiledExpression::BindPlayerVitals() const
{
    const auto& vitals = tickCache_->PlayerVitals();
    p_HPPercent = vitals.HPPercent;
    p_ESPercent = vitals.ESPercent;
    p_MPPercent = vitals.MPPercent;
    p_CurrentHP = vitals.CurrentHP;
    p_MaxHP     = vitals.MaxHP;
    p_CurrentES = vitals.CurrentES;
    p_MaxES     = vitals.MaxES;
    p_CurrentMP = vitals.CurrentMP;
    p_MaxMP     = vitals.MaxMP;
}

bool CompiledExpression::CompileExpressionString(
    const std::string& rawExpressionString, std::string& outErrorMessage)
{
    expression_.reset();
    monsterQueries_.clear();
    AutoReflex::Scripting::Internal::PreprocessedRule rule;
    if (!AutoReflex::Scripting::Internal::PreprocessRule(rawExpressionString, rule, outErrorMessage)) {
        return false;
    }
    buffNeedles_ = std::move(rule.BuffNames);
    pathNeedles_ = std::move(rule.PathNames);
    for (auto& needle : pathNeedles_) LowerAsciiInPlace(needle);

    symbolTable_->add_function("hasBuffIdx", &HasBuffIdxThunk);
    symbolTable_->add_function("hasBuffValueIdx", &HasBuffValueIdxThunk);
    symbolTable_->add_function("buffValueEqualsIdx", &BuffValueEqualsIdxThunk);
    symbolTable_->add_function("pathContainsIdx", &PathContainsIdxThunk);
    symbolTable_->add_function("cursorInRange", &CursorInRangeThunk);
    symbolTable_->add_function("autoReflexMonsterCount", &CountMonstersThunk);

    parser_t parser;
    auto expression = std::make_unique<expression_t>();
    expression->register_symbol_table(*symbolTable_);
    if (!parser.compile(rule.Expression, *expression)) {
        outErrorMessage = parser.error() + "\nTranslated: " + rule.Expression;
        return false;
    }

    usesEntityContext_ = rule.UsesEntityContext;
    needsHostileMonsters_ = needsFriendlyMonsters_ = usesEntityContext_ && rule.MonsterQueries.empty();
    std::string cursorSymbols = rule.Expression;
    for (const auto& query : rule.MonsterQueries) {
        auto predicate = std::make_unique<expression_t>();
        predicate->register_symbol_table(*symbolTable_);
        if (!parser.compile(query.Predicate, *predicate)) {
            outErrorMessage = parser.error() + "\nMonster filter: " + query.Predicate;
            return false;
        }
        monsterQueries_.push_back({std::move(predicate), query.Friendly});
        (query.Friendly ? needsFriendlyMonsters_ : needsHostileMonsters_) = true;
        cursorSymbols += query.Predicate;
    }
    LowerAsciiInPlace(cursorSymbols);
    needsCursorPx_ = cursorSymbols.find("e_cursordistpx") != std::string::npos;
    usesCursorVariables_ = needsCursorPx_ || cursorSymbols.find("e_cursordistsq") != std::string::npos;

    // Common standalone presence checks can stop at the first match.
    std::erase_if(rule.Expression, [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
    stopAfterFirstMatch_ = monsterQueries_.size() == 1 &&
        (rule.Expression == "autoReflexMonsterCount(0)>0" ||
         rule.Expression == "autoReflexMonsterCount(0)==0" ||
         rule.Expression == "autoReflexMonsterCount(0)!=0" ||
         rule.Expression == "autoReflexMonsterCount(0)>=1" ||
         rule.Expression == "autoReflexMonsterCount(0)");
    expression_ = std::move(expression);
    outErrorMessage.clear();
    return true;
}

bool CompiledExpression::Evaluate(
    const AutoReflex::Core::EvalTickCache& tickCache, MonsterCandidates hostile, MonsterCandidates friendly) const
{
    if (!expression_) return false;

    const ActiveExpression active(this);
    tickCache_ = &tickCache;

    bool matched = false;
    if (usesEntityContext_) {
        const auto matches = [&](const PluginSDK::Entity* entity) {
            BindPlayerVitals();
            BindEntity(*entity);
            return EvaluateEntityPredicate(*expression_);
        };
        matched = (needsHostileMonsters_ && std::ranges::any_of(hostile, matches)) ||
            (needsFriendlyMonsters_ && std::ranges::any_of(friendly, matches));
    } else {
        hostileCandidates_ = hostile;
        friendlyCandidates_ = friendly;
        monsterCounts_.assign(monsterQueries_.size(), -1);
        BindPlayerVitals();
        matched = expression_->value() != 0.0;
        hostileCandidates_ = {};
        friendlyCandidates_ = {};
    }
    curEnt_ = nullptr;
    tickCache_ = nullptr;
    return matched;
}

void CompiledExpression::BindEntity(const PluginSDK::Entity& entity) const
{
    e_Id            = static_cast<double>(entity.Id);
    e_IsValid       = entity.IsValid ? 1.0 : 0.0;
    e_Rarity        = static_cast<double>(entity.Rarity);
    e_EntityState   = static_cast<double>(static_cast<int>(entity.EntityState));
    e_GridPositionX = static_cast<double>(entity.GridPositionX);
    e_GridPositionY = static_cast<double>(entity.GridPositionY);
    e_WorldX        = static_cast<double>(entity.WorldX);
    e_WorldY        = static_cast<double>(entity.WorldY);
    e_WorldZ        = static_cast<double>(entity.WorldZ);
    e_CurrentHP     = static_cast<double>(entity.CurrentHP);
    e_MaxHP         = static_cast<double>(entity.MaxHP);
    e_CurrentES     = static_cast<double>(entity.CurrentES);
    e_MaxES         = static_cast<double>(entity.MaxES);
    e_IsSleeping    = entity.IsSleeping ? 1.0 : 0.0;
    e_Reaction      = static_cast<double>(entity.Reaction);

    curEnt_ = &entity;
    buffMatches_.assign(buffNeedles_.size(), BuffMatch{});

    if (!pathNeedles_.empty()) {
        pathResultCache_.assign(pathNeedles_.size(), -1);
        pathLowerReady_ = false;
    }

    e_CursorDistPx = 1.0e9;
    e_CursorDistSq = 1.0e18;
    cursorDistanceReady_ = false;
    if (usesCursorVariables_) CursorDistanceSquared();

}

bool CompiledExpression::EvaluateEntityPredicate(const expression_t& predicate) const
{
    const std::vector<PluginSDK::Buff>* dbgPtr = nullptr;
    const bool dumpEnabled = AutoReflex::Scripting::Internal::GetIsBuffsDebugDumpEnabled();
    if (dumpEnabled && !buffNeedles_.empty()) {
        dbgPtr = GetBuffsDataCached();
        AutoReflex::Scripting::Internal::AppendBuffsDebugDumpLine(
            *curEnt_,
            dbgPtr,
            dbgPtr ? "Evaluate" : "Evaluate_NoBuffsAddr");
    }

    const double result = predicate.value();

    if (dumpEnabled && result != 0.0) {
        if (!dbgPtr && !buffNeedles_.empty()) {
            dbgPtr = GetBuffsDataCached();
        }
        AutoReflex::Scripting::Internal::AppendBuffsDebugDumpLine(
            *curEnt_, dbgPtr, "Evaluate_TRUE");
    }

    return result != 0.0;
}

double CompiledExpression::CountMonsters(size_t index) const
{
    const auto& query = monsterQueries_[index];
    if (curEnt_) {
        // Raw entity rules test their DSL filters on the same bound entity.
        evaluatingQuery_ = true;
        const bool matches = query.Predicate->value() != 0.0;
        evaluatingQuery_ = false;
        return matches;
    }

    auto& count = monsterCounts_[index];
    if (count >= 0) return count;

    count = 0;
    evaluatingQuery_ = true;
    const auto candidates = query.Friendly ? friendlyCandidates_ : hostileCandidates_;
    for (const auto* entity : candidates) {
        BindEntity(*entity);
        if (EvaluateEntityPredicate(*query.Predicate)) {
            ++count;
            if (stopAfterFirstMatch_) break;
        }
    }
    curEnt_ = nullptr;
    evaluatingQuery_ = false;
    return count;
}

double CompiledExpression::CursorDistanceSquared() const
{
    if (!curEnt_) return 1.0e18;
    if (!cursorDistanceReady_) {
        tickCache_->GetOrComputeCursorDistance(
            *curEnt_, needsCursorPx_, e_CursorDistSq, e_CursorDistPx);
        cursorDistanceReady_ = true;
    }
    return e_CursorDistSq;
}

const std::vector<PluginSDK::Buff>* CompiledExpression::GetBuffsDataCached(bool preferAggregated) const
{
    return curEnt_ ? tickCache_->GetOrLoadBuffs(curEnt_->Components.Buffs, preferAggregated) : nullptr;
}

CompiledExpression::BuffMatch CompiledExpression::FindBuff(int idx, bool preferAggregated) const
{
    if (!tickCache_ || !curEnt_ || idx < 0 || static_cast<size_t>(idx) >= buffMatches_.size()) {
        return {};
    }

    auto& match = buffMatches_[idx];
    if (match.lookedUp) return match;

    const auto* buffs = GetBuffsDataCached(preferAggregated);
    if (!buffs || buffs->empty()) {
        AutoReflex::Scripting::Internal::AppendBuffsDebugDumpLine(*curEnt_, nullptr, "ReadBuffsComponent_NoAddr");
    } else {
        AutoReflex::Scripting::Internal::AppendBuffsDebugDumpLine(*curEnt_, buffs, "ReadBuffsComponent");
        for (const auto& buff : *buffs) {
            if (buff.Name == buffNeedles_[idx]) {
                match.found = true;
                match.charges += buff.Charges;
            }
        }
    }
    match.lookedUp = true;
    return match;
}

bool CompiledExpression::HasBuffIdx(int idx) const
{
    return FindBuff(idx).found;
}

double CompiledExpression::HasBuffValueIdx(int idx) const
{
    return FindBuff(idx, true).charges;
}

bool CompiledExpression::BuffValueEqualsIdx(int idx, double value) const
{
    const auto match = FindBuff(idx, true);
    return match.found && match.charges == value;
}

bool CompiledExpression::PathContainsIdx(int idx) const
{
    if (!curEnt_) return false;
    if (idx < 0 || idx >= static_cast<int>(pathNeedles_.size())) return false;

    if (idx < static_cast<int>(pathResultCache_.size()) && pathResultCache_[idx] != -1)
        return pathResultCache_[idx] == 1;

    if (!pathLowerReady_) {
        pathLowerScratch_ = AutoReflex::Game::ConvertWideStringUtf16ToUtf8String(curEnt_->Path);
        LowerAsciiInPlace(pathLowerScratch_);
        pathLowerReady_ = true;
    }

    const bool ok = pathLowerScratch_.find(pathNeedles_[idx]) != std::string::npos;
    if (idx < static_cast<int>(pathResultCache_.size())) pathResultCache_[idx] = ok ? 1 : 0;
    return ok;
}
