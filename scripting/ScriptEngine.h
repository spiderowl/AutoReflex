// AutoReflex - ScriptEngine.h
// EXPRTK-based expression evaluation engine.

#pragma once

#include "plugin_sdk/PluginSDK.h"

#include <string>
#include <memory>
#include <span>
#include <vector>
#include <cstdint>

namespace AutoReflex::Core { class EvalTickCache; }

namespace exprtk {
template <typename T> class expression;
template <typename T> class symbol_table;
}

class CompiledExpression {
public:
    using MonsterCandidates = std::span<const PluginSDK::Entity* const>;

    CompiledExpression();
    ~CompiledExpression();

    bool CompileExpressionString(const std::string& rawExpressionString, std::string& outErrorMessage);

    bool Evaluate(const AutoReflex::Core::EvalTickCache& tickCache,
        MonsterCandidates hostile = {}, MonsterCandidates friendly = {}) const;

    bool HasCompiledExpression() const { return expression_ != nullptr; }
    bool NeedsHostileMonsters() const { return needsHostileMonsters_; }
    bool NeedsFriendlyMonsters() const { return needsFriendlyMonsters_; }

    bool   HasBuffIdx(int idx) const;
    double HasBuffValueIdx(int idx) const;
    bool   BuffValueEqualsIdx(int idx, double value) const;
    bool   PathContainsIdx(int idx) const;

private:
    struct MonsterQuery {
        std::unique_ptr<exprtk::expression<double>> Predicate;
        bool Friendly;
    };

    struct BuffMatch {
        bool lookedUp = false;
        bool found = false;
        double charges = 0.0;
    };

    void BindPlayerVitals() const;
    void BindEntity(const PluginSDK::Entity& entity) const;
    bool EvaluateEntityPredicate(const exprtk::expression<double>& predicate) const;
    static double CursorInRangeThunk(double radius);
    static double CountMonstersThunk(double index);
    double CountMonsters(size_t index) const;
    double CursorDistanceSquared() const;
    BuffMatch FindBuff(int idx, bool preferAggregated = false) const;

    std::vector<std::string> buffNeedles_;
    std::vector<std::string> pathNeedles_;

    std::unique_ptr<exprtk::symbol_table<double>> symbolTable_;
    std::unique_ptr<exprtk::expression<double>> expression_;
    std::vector<MonsterQuery> monsterQueries_;
    mutable std::vector<int> monsterCounts_;
    mutable MonsterCandidates hostileCandidates_;
    mutable MonsterCandidates friendlyCandidates_;
    mutable bool evaluatingQuery_ = false;
    bool usesEntityContext_ = false;
    bool needsHostileMonsters_ = false;
    bool needsFriendlyMonsters_ = false;
    bool stopAfterFirstMatch_ = false;

    mutable double e_Id;
    mutable double e_IsValid;
    mutable double e_Rarity;
    mutable double e_EntityState;
    mutable double e_GridPositionX;
    mutable double e_GridPositionY;
    mutable double e_WorldX;
    mutable double e_WorldY;
    mutable double e_WorldZ;
    mutable double e_CurrentHP;
    mutable double e_MaxHP;
    mutable double e_CurrentES;
    mutable double e_MaxES;
    mutable double e_IsSleeping;
    mutable double e_CursorDistPx = 1.0e9;
    mutable double e_CursorDistSq = 1.0e18;
    mutable double e_Reaction;

    mutable double p_HPPercent;
    mutable double p_ESPercent;
    mutable double p_MPPercent;
    mutable double p_CurrentHP;
    mutable double p_MaxHP;
    mutable double p_CurrentES;
    mutable double p_MaxES;
    mutable double p_CurrentMP;
    mutable double p_MaxMP;

    mutable const AutoReflex::Core::EvalTickCache* tickCache_ = nullptr;
    mutable const PluginSDK::Entity* curEnt_ = nullptr;

    mutable std::vector<BuffMatch> buffMatches_;
    mutable std::vector<int8_t>  pathResultCache_;

    mutable std::string pathLowerScratch_;
    mutable bool        pathLowerReady_ = false;

    mutable bool cursorDistanceReady_ = false;
    bool usesCursorVariables_ = false;
    bool needsCursorPx_ = false;

    const std::vector<PluginSDK::Buff>* GetBuffsDataCached(bool preferAggregated = false) const;
};

class ScriptEngine {
public:
    static void SetBuffsDumpPath(const std::string& buffsDumpFilePath);
    static void SetBuffsDumpEnabled(bool isBuffsDumpEnabled);
};
