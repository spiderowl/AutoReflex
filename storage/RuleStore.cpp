// AutoReflex - RuleStore.cpp
// Persists rules to rules/<name>.json

#include "RuleStore.h"

#include <Windows.h>

#include <charconv>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string_view>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace AutoReflex { namespace Storage {

// ── JSON string helpers ─────────────────────────────────────────────

std::string RuleStore::escapeJson(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 20);
    for (char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    constexpr char hex[] = "0123456789ABCDEF";
                    out += "\\u00";
                    out += hex[static_cast<unsigned char>(c) >> 4];
                    out += hex[static_cast<unsigned char>(c) & 0x0F];
                } else {
                    out += c;
                }
                break;
        }
    }
    return out;
}

fs::path RuleStore::RuleFilePath(const std::string& name) const {
    const auto fileName = name + ".json";
    return m_RulesDir / fs::path(std::u8string(fileName.begin(), fileName.end()));
}

namespace {

struct JsonField {
    std::string text;
    bool quoted = false;
};
using RuleFields = std::map<std::string, JsonField, std::less<>>;

bool ReadDigits(std::string_view& text) {
    if (text.empty()) return false;
    const auto end = text.find_first_not_of("0123456789");
    if (end == 0) return false;
    text.remove_prefix(end == std::string_view::npos ? text.size() : end);
    return true;
}

bool IsJsonNumber(std::string_view text) {
    if (text.starts_with('-')) text.remove_prefix(1);
    if (text.starts_with('0')) text.remove_prefix(1);
    else if (!ReadDigits(text)) return false;
    if (text.starts_with('.')) {
        text.remove_prefix(1);
        if (!ReadDigits(text)) return false;
    }
    if (text.starts_with('e') || text.starts_with('E')) {
        text.remove_prefix(1);
        if (text.starts_with('-') || text.starts_with('+')) text.remove_prefix(1);
        if (!ReadDigits(text)) return false;
    }
    return text.empty();
}

class RuleFileReader {
public:
    explicit RuleFileReader(std::string_view source) : remaining_(source) {}

    bool ReadFields(RuleFields& fields) {
        if (!ReadObject(&fields, 0)) return false;
        SkipWhitespace();
        return remaining_.empty();
    }

private:
    std::string_view remaining_;

    void SkipWhitespace() {
        const auto nonspace = remaining_.find_first_not_of(" \t\r\n");
        remaining_.remove_prefix(nonspace == std::string_view::npos ? remaining_.size() : nonspace);
    }

    bool Consume(char token) {
        SkipWhitespace();
        if (!remaining_.starts_with(token)) return false;
        remaining_.remove_prefix(1);
        return true;
    }

    bool ReadHex(wchar_t& codeUnit) {
        if (remaining_.size() < 4) return false;
        unsigned int number = 0;
        const auto* end = remaining_.data() + 4;
        const auto result = std::from_chars(remaining_.data(), end, number, 16);
        if (result.ec != std::errc{} || result.ptr != end) return false;
        codeUnit = static_cast<wchar_t>(number);
        remaining_.remove_prefix(4);
        return true;
    }

    bool ReadUnicode(std::string& value) {
        wchar_t units[2]{};
        if (!ReadHex(units[0])) return false;
        int count = 1;
        if (units[0] >= 0xD800 && units[0] <= 0xDBFF) {
            if (!remaining_.starts_with("\\u")) return false;
            remaining_.remove_prefix(2);
            if (!ReadHex(units[1])) return false;
            count = 2;
        }
        char utf8[4];
        const int bytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, units, count,
            utf8, sizeof(utf8), nullptr, nullptr);
        if (bytes == 0) return false;
        value.append(utf8, static_cast<size_t>(bytes));
        return true;
    }

    bool ReadString(std::string& value) {
        if (!Consume('"')) return false;
        while (!remaining_.empty()) {
            const char c = remaining_.front();
            remaining_.remove_prefix(1);
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                value += c;
                continue;
            }
            if (remaining_.empty()) return false;
            const char escaped = remaining_.front();
            remaining_.remove_prefix(1);
            switch (escaped) {
                case '"': case '\\': case '/': value += escaped; break;
                case 'b': value += '\b'; break;
                case 'f': value += '\f'; break;
                case 'n': value += '\n'; break;
                case 'r': value += '\r'; break;
                case 't': value += '\t'; break;
                case 'u': if (!ReadUnicode(value)) return false; break;
                default: return false;
            }
        }
        return false;
    }

    bool ReadObject(RuleFields* fields, unsigned depth) {
        if (!Consume('{')) return false;
        if (Consume('}')) return true;
        do {
            std::string key;
            JsonField value;
            if (!ReadString(key) || !Consume(':') || !ReadValue(value, depth + 1)) return false;
            if (fields && !fields->emplace(std::move(key), std::move(value)).second) return false;
        } while (Consume(','));
        return Consume('}');
    }

    bool ReadValue(JsonField& value, unsigned depth) {
        // Rule fields are scalars. Bound nesting when skipping optional metadata.
        if (depth > 64) return false;
        SkipWhitespace();
        if (remaining_.starts_with('{')) return ReadObject(nullptr, depth);
        if (Consume('[')) {
            if (Consume(']')) return true;
            do {
                JsonField element;
                if (!ReadValue(element, depth + 1)) return false;
            } while (Consume(','));
            return Consume(']');
        }
        if (remaining_.starts_with('"')) {
            value.quoted = true;
            return ReadString(value.text);
        }

        const auto token = remaining_.substr(0, remaining_.find_first_of(" \t\r\n,}]"));
        if (token != "true" && token != "false" && token != "null" && !IsJsonNumber(token)) return false;
        value.text = token;
        remaining_.remove_prefix(token.size());
        return true;
    }
};

template<class Number>
bool ReadNumber(const RuleFields& fields, std::string_view key, Number& number)
{
    const auto field = fields.find(key);
    if (field == fields.end()) return true;
    const std::string_view text = field->second.text;
    const auto digits = text.starts_with('-') ? text.substr(1) : text;
    if (digits.empty() || digits.front() < '0' || digits.front() > '9') return false;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, number);
    return result.ec == std::errc{} && result.ptr == end;
}

} // namespace

// ── RuleStore implementation ────────────────────────────────────────

RuleStore::RuleStore(fs::path rulesDirectoryPath)
    : m_RulesDir(std::move(rulesDirectoryPath))
{
    std::error_code error;
    fs::create_directories(m_RulesDir, error);
}

bool RuleStore::SaveRule(const Rules::Rule& rule) {
    return WriteRule(rule, true) == RuleWriteResult::Saved;
}

RuleWriteResult RuleStore::CreateRule(const Rules::Rule& rule) {
    return WriteRule(rule, false);
}

RuleWriteResult RuleStore::WriteRule(const Rules::Rule& rule, bool replaceExisting) {
    const auto path = RuleFilePath(rule.Name);
    wchar_t temporaryPath[MAX_PATH];
    if (!::GetTempFileNameW(path.parent_path().c_str(), L"AR", 0, temporaryPath)) {
        return RuleWriteResult::Failed;
    }

    // Publish the complete JSON only after the stream closes successfully.
    std::ofstream file{fs::path(temporaryPath)};
    file << "{\n";
    file << "  \"Name\": \"" << escapeJson(rule.Name) << "\",\n";
    file << "  \"Enabled\": " << (rule.Enabled ? "true" : "false") << ",\n";
    file << "  \"Key\": " << static_cast<int>(rule.Key) << ",\n";
    file << "  \"CooldownSec\": " << rule.CooldownSec << ",\n";
    file << "  \"WaitAfterPressMs\": " << rule.WaitAfterPressMs << ",\n";
    file << "  \"Order\": " << rule.Order << ",\n";
    file << "  \"ScriptBody\": \"" << escapeJson(rule.ScriptBody) << "\",\n";
    file << "  \"CompileError\": \"" << escapeJson(rule.CompileError) << "\"\n";
    file << "}\n";

    file.close();
    const DWORD moveFlags = replaceExisting ? MOVEFILE_REPLACE_EXISTING : 0;
    if (file && ::MoveFileExW(temporaryPath, path.c_str(), moveFlags)) {
        return RuleWriteResult::Saved;
    }

    const DWORD error = file ? ::GetLastError() : ERROR_WRITE_FAULT;
    ::DeleteFileW(temporaryPath);
    if (!replaceExisting && (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS)) {
        return RuleWriteResult::NameInUse;
    }
    return RuleWriteResult::Failed;
}

bool RuleStore::LoadRuleFromDiskByName(const std::string& ruleName, Rules::Rule& outRule, std::string* error) const {
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    std::ifstream file(RuleFilePath(ruleName), std::ios::binary);
    if (!file) return fail("Could not open the file");

    std::stringstream buffer;
    buffer << file.rdbuf();
    if (file.bad() || buffer.bad()) return fail("Could not read the file");
    const std::string contents = buffer.str();
    std::string_view json = contents;
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3);

    RuleFields fields;
    if (!RuleFileReader(json).ReadFields(fields)) return fail("Invalid rule JSON");

    const auto script = fields.find("ScriptBody");
    if (script == fields.end() || !script->second.quoted) return fail("ScriptBody must be a string");

    Rules::Rule rule;
    rule.Name = ruleName;
    rule.CooldownSec = 0.5f;
    if (!ReadNumber(fields, "CooldownSec", rule.CooldownSec) || rule.CooldownSec < 0.0f) {
        return fail("CooldownSec must be a finite nonnegative number");
    }
    if (!ReadNumber(fields, "WaitAfterPressMs", rule.WaitAfterPressMs) ||
        rule.WaitAfterPressMs < 0.0f ||
        static_cast<double>(rule.WaitAfterPressMs) > std::numeric_limits<int>::max()) {
        return fail("WaitAfterPressMs is outside the supported range");
    }
    if (!ReadNumber(fields, "Order", rule.Order)) return fail("Order must be an integer");

    int key = 0;
    if (!ReadNumber(fields, "Key", key) || key < 0 || key >= 0xFF) {
        return fail("Key must be a Windows virtual key or zero");
    }
    rule.Key = static_cast<uint16_t>(key);
    if (const auto enabled = fields.find("Enabled"); enabled != fields.end()) {
        if (enabled->second.text == "true") rule.Enabled = true;
        else if (enabled->second.text != "false") return fail("Enabled must be true or false");
    }
    rule.ScriptBody = script->second.text;
    outRule = std::move(rule);
    if (error) error->clear();
    return true;
}

bool RuleStore::DeleteRuleFromDiskByName(const std::string& ruleName) {
    return fs::remove(RuleFilePath(ruleName));
}

bool RuleStore::RenameRuleOnDisk(const std::string& oldRuleName, const std::string& newRuleName) {
    const auto oldPath = RuleFilePath(oldRuleName);
    const auto newPath = RuleFilePath(newRuleName);
    return ::MoveFileW(oldPath.c_str(), newPath.c_str()) != 0;
}

std::vector<std::string> RuleStore::ListRuleNames() const {
    std::vector<std::string> names;


    for (const auto& entry : fs::directory_iterator(m_RulesDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            const auto stem = entry.path().stem().u8string();
            names.emplace_back(stem.begin(), stem.end());
        }
    }

    std::sort(names.begin(), names.end());
    return names;
}

bool RuleStore::LoadAllRulesFromDisk(std::vector<Rules::Rule>& outRules, std::vector<std::string>& errors) const {
    std::vector<std::string> names;
    try {
        names = ListRuleNames();
    } catch (const fs::filesystem_error& e) {
        errors.emplace_back(std::string("Could not list rule files: ") + e.what());
        return false;
    }

    std::vector<Rules::Rule> loaded;
    for (const auto& name : names) {
        Rules::Rule rule;
        std::string error;
        if (LoadRuleFromDiskByName(name, rule, &error)) {
            loaded.push_back(std::move(rule));
        } else {
            errors.push_back("Skipped " + name + ".json: " + error);
        }
    }
    std::stable_sort(loaded.begin(), loaded.end(), [](const Rules::Rule& a, const Rules::Rule& b) {
        return a.Order < b.Order;
    });
    outRules.swap(loaded);
    return true;
}

} } // namespace AutoReflex::Storage
