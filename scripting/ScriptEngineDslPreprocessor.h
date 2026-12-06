// AutoReflex - Preprocesses the rule DSL for ExprTk.

#pragma once

#include <string>
#include <vector>

namespace AutoReflex::Scripting::Internal {

struct MonsterQuerySource {
    std::string Predicate;
    bool Friendly = false;
};

struct PreprocessedRule {
    std::string Expression;
    std::vector<MonsterQuerySource> MonsterQueries;
    std::vector<std::string> BuffNames;
    std::vector<std::string> PathNames;
    bool UsesEntityContext = false;
};

bool PreprocessRule(const std::string& source, PreprocessedRule& rule, std::string& error);

} // namespace AutoReflex::Scripting::Internal
