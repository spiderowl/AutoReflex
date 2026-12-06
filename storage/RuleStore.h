// AutoReflex - RuleStore
// Persists individual rules to rules/<name>.json

#pragma once

#include "../rules/Rule.h"
#include <filesystem>
#include <string>
#include <vector>

namespace AutoReflex {
namespace Storage {

enum class RuleWriteResult { Saved, NameInUse, Failed };

class RuleStore {
public:
    explicit RuleStore(std::filesystem::path rulesDirectoryPath);

    /** Saves a single rule to disk. */
    bool SaveRule(const Rules::Rule& rule);
    RuleWriteResult CreateRule(const Rules::Rule& rule);

    /**
     * Loads a single rule from disk.
     *
     * @param ruleName File stem under the rules directory.
     * @param outRule Output rule populated on success.
     * @returns True on success; otherwise false.
     */
    bool LoadRuleFromDiskByName(const std::string& ruleName, Rules::Rule& outRule,
        std::string* error = nullptr) const;

    /** Deletes a rule file from disk. */
    bool DeleteRuleFromDiskByName(const std::string& ruleName);

    /** Renames a rule by moving its JSON file on disk. */
    bool RenameRuleOnDisk(const std::string& oldRuleName, const std::string& newRuleName);

    /** Lists all rule names currently present on disk. */
    std::vector<std::string> ListRuleNames() const;

    /**
     * Loads valid rule files in evaluation order.
     *
     * @param outRules Output vector populated and sorted by `Order`.
     * @param errors Receives an explanation for each skipped file or a directory error.
     * @returns False if the directory could not be read.
     */
    bool LoadAllRulesFromDisk(std::vector<Rules::Rule>& outRules, std::vector<std::string>& errors) const;

private:
    std::filesystem::path m_RulesDir;
    RuleWriteResult WriteRule(const Rules::Rule& rule, bool replaceExisting);

    // JSON helpers
    std::filesystem::path RuleFilePath(const std::string& name) const;
    static std::string escapeJson(const std::string& s);
};

} // namespace Storage
} // namespace AutoReflex
