// AutoReflex - Preprocesses the rule DSL for ExprTk.

#include "ScriptEngineDslPreprocessor.h"

#include <algorithm>
#include <string_view>

namespace AutoReflex::Scripting::Internal {
namespace {

constexpr std::string_view kWhitespace = " \t\r\n";

std::string_view Trim(std::string_view text)
{
    const auto start = text.find_first_not_of(kWhitespace);
    if (start == std::string_view::npos) return {};
    return text.substr(start, text.find_last_not_of(kWhitespace) - start + 1);
}

void SkipWhitespace(std::string_view text, size_t& pos)
{
    while (pos < text.size() && kWhitespace.find(text[pos]) != std::string_view::npos) ++pos;
}

bool IsIdentifierStart(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

std::string_view ReadIdentifier(std::string_view text, size_t& pos)
{
    const size_t start = pos;
    if (pos < text.size() && IsIdentifierStart(text[pos])) {
        while (++pos < text.size()) {
            const char c = text[pos];
            if (!IsIdentifierStart(c) && !(c >= '0' && c <= '9')) break;
        }
    }
    return text.substr(start, pos - start);
}

bool IsQuote(char c) { return c == '"' || c == '\''; }

bool SkipQuoted(std::string_view text, size_t& pos)
{
    const char quote = text[pos++];
    while (pos < text.size()) {
        const char c = text[pos++];
        if (c == quote) return true;
        if (c == '\\' && pos < text.size()) ++pos;
    }
    return false;
}

bool ReadArguments(std::string_view text, size_t& pos, std::vector<std::string_view>& args)
{
    SkipWhitespace(text, pos);
    if (pos == text.size() || text[pos++] != '(') return false;

    size_t start = pos;
    int depth = 0;
    while (pos < text.size()) {
        const char c = text[pos];
        if (IsQuote(c)) {
            if (!SkipQuoted(text, pos)) return false;
            continue;
        }
        if (depth == 0 && (c == ',' || c == ')')) {
            const auto arg = Trim(text.substr(start, pos - start));
            if (arg.empty()) return false;
            args.push_back(arg);
            start = pos + 1;
            if (c == ')') {
                ++pos;
                return true;
            }
        }
        if (c == '(' || c == '[' || c == '{') ++depth;
        if (c == ')' || c == ']' || c == '}') --depth;
        ++pos;
    }
    return false;
}

std::string ReadName(std::string_view arg)
{
    if (arg.size() < 2 || !IsQuote(arg.front()) || arg.back() != arg.front()) {
        return std::string(arg);
    }

    const char quote = arg.front();
    arg.remove_prefix(1);
    arg.remove_suffix(1);
    std::string name;
    for (size_t i = 0; i < arg.size(); ++i) {
        if (arg[i] == '\\' && i + 1 < arg.size() && (arg[i + 1] == quote || arg[i + 1] == '\\')) ++i;
        name += arg[i];
    }
    return name;
}

std::string InternName(std::vector<std::string>& names, std::string name)
{
    const auto it = std::ranges::find(names, name);
    const auto index = static_cast<size_t>(it - names.begin());
    if (it == names.end()) names.push_back(std::move(name));
    return std::to_string(index);
}

bool BuildRarityFilter(std::string_view arg, std::string& filter, std::string& error)
{
    constexpr std::string_view rarities[]{"normal", "magic", "rare", "unique"};
    bool any = false;
    for (;;) {
        const auto separator = arg.find('|');
        auto token = Trim(arg.substr(0, separator));
        if (token == "any") {
            any = true;
        } else {
            const bool atLeast = token.starts_with("atleast");
            if (atLeast) token.remove_prefix(std::string_view("atleast").size());
            const auto rarity = std::ranges::find(rarities, token);
            if (rarity == std::end(rarities)) {
                error = "Unknown type() value: " + std::string(Trim(arg.substr(0, separator)));
                return false;
            }
            if (!filter.empty()) filter += " or ";
            filter += "(e_Rarity" + std::string(atLeast ? ">=" : "==") +
                std::to_string(rarity - std::begin(rarities)) + ")";
        }

        if (separator == std::string_view::npos) break;
        arg.remove_prefix(separator + 1);
    }
    filter = any ? std::string{} : "(" + filter + ")";
    return true;
}

bool ReadMonsterQuery(std::string_view source, size_t& pos, bool friendly,
    PreprocessedRule& rule, std::string& error)
{
    std::string predicate = friendly ? "(e_Reaction==2)" : "(e_Reaction==0)";
    predicate += " & (e_CurrentHP>0) & (e_IsSleeping==0)";
    std::string cursorFilters;
    std::string pathFilters;
    std::string buffFilters;

    for (;;) {
        SkipWhitespace(source, pos);
        if (pos == source.size() || source[pos] != '.') break;
        ++pos;
        SkipWhitespace(source, pos);
        const auto method = ReadIdentifier(source, pos);
        std::vector<std::string_view> args;
        const size_t argCount = method == "hasBuffValue" ? 2 : 1;
        if (!ReadArguments(source, pos, args) || args.size() != argCount) {
            error = std::string(method) + "() expects " + std::to_string(argCount) + " argument(s)";
            return false;
        }

        if (method == "nearCursor") {
            cursorFilters += " & cursorInRange(" + std::string(args[0]) + ")";
        } else if (method == "type") {
            std::string rarity;
            if (!BuildRarityFilter(args[0], rarity, error)) return false;
            if (!rarity.empty()) predicate += " & " + rarity;
        } else if (method == "hasName") {
            pathFilters += " & pathContainsIdx(" + InternName(rule.PathNames, ReadName(args[0])) + ")";
        } else if (method == "hasBuff" || method == "notHasBuff" || method == "hasBuffValue") {
            const auto index = InternName(rule.BuffNames, ReadName(args[0]));
            if (method == "hasBuffValue") {
                buffFilters += " & buffValueEqualsIdx(" + index + "," + std::string(args[1]) + ")";
            } else {
                const std::string check = "hasBuffIdx(" + index + ")";
                buffFilters += method == "hasBuff" ? " & " + check : " & (" + check + "==0)";
            }
        } else {
            error = "Unknown monster filter: " + std::string(method);
            return false;
        }
    }

    predicate += cursorFilters.empty() ? " & cursorInRange(200)" : cursorFilters;
    predicate += pathFilters + buffFilters;
    predicate += " & (hasBuffIdx(" + InternName(rule.BuffNames, "hidden_monster") + ")==0)";
    const auto index = rule.MonsterQueries.size();
    rule.MonsterQueries.push_back({std::move(predicate), friendly});
    rule.Expression += "autoReflexMonsterCount(" + std::to_string(index) + ")";
    return true;
}

} // namespace

bool PreprocessRule(const std::string& source, PreprocessedRule& rule, std::string& error)
{
    rule = {};
    error.clear();
    rule.Expression.reserve(source.size());
    size_t pos = 0;
    while (pos < source.size()) {
        const size_t start = pos;
        const char c = source[pos];
        if (IsQuote(c)) {
            if (!SkipQuoted(source, pos)) {
                error = "String is not closed";
                return false;
            }
            rule.Expression.append(source, start, pos - start);
            continue;
        }

        if (source.compare(pos, 2, "//") == 0 || c == '#') {
            const size_t next = source.find('\n', pos);
            pos = next == std::string::npos ? source.size() : next;
            rule.Expression.append(source, start, pos - start);
            continue;
        }
        if (source.compare(pos, 2, "/*") == 0) {
            const size_t end = source.find("*/", pos + 2);
            if (end == std::string::npos) {
                error = "Comment is not closed";
                return false;
            }
            pos = end + 2;
            rule.Expression.append(source, start, pos - start);
            continue;
        }

        const auto token = ReadIdentifier(source, pos);
        if (token.empty()) {
            rule.Expression += source[pos++];
        } else if (token == "monsterCount" || token == "friendlyMonsterCount") {
            if (!ReadMonsterQuery(source, pos, token == "friendlyMonsterCount", rule, error)) return false;
        } else if (token == "hasBuff" || token == "hasBuffValue" || token == "pathContains") {
            std::vector<std::string_view> args;
            if (!ReadArguments(source, pos, args) || args.size() != 1 || !IsQuote(args[0].front())) {
                error = std::string(token) + "() expects one quoted name";
                return false;
            }
            const auto index = InternName(token == "pathContains" ? rule.PathNames : rule.BuffNames, ReadName(args[0]));
            rule.Expression += std::string(token) + "Idx(" + index + ")";
            rule.UsesEntityContext = true;
        } else {
            rule.Expression += token;
            if (token.starts_with("e_") || token.starts_with("E_")) rule.UsesEntityContext = true;
        }
    }
    return true;
}

} // namespace AutoReflex::Scripting::Internal
