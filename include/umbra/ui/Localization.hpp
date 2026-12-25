#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace umbra::ui {

struct NamedFormatArg {
    std::string_view name{};
    std::string_view value{};
};

struct DialogueLine {
    std::string speaker_key{};
    std::string text_key{};
    std::string portrait_id{}; // optional
};

struct DialogueSequence {
    std::string id{};
    std::vector<DialogueLine> lines{};
};

class LocalizationTable {
public:
    LocalizationTable() = default;

    /// Loads a key->text table from CSV source text ("chave,pt-BR").
    [[nodiscard]] std::expected<void, std::string> load_csv_text(
        std::string_view csv_text,
        std::string_view locale_name = "pt-BR");

    [[nodiscard]] std::expected<void, std::string> load_csv_file(
        const std::string& path,
        std::string_view locale_name = "pt-BR");

    /// Generates an accented + ~40%-expanded pseudo-locale table from a base table.
    [[nodiscard]] static LocalizationTable build_pseudo_locale(
        const LocalizationTable& base,
        std::string_view locale_name = "qps-PLOC");

    void register_locale(std::string locale_name, std::unordered_map<std::string, std::string> entries);
    bool set_locale(std::string_view locale_name) noexcept;
    [[nodiscard]] std::string_view active_locale() const noexcept { return active_locale_; }

    /// Looks up key in active locale. Returns visible "[MISSING:<key>]" marker & increments counter if absent.
    [[nodiscard]] std::string_view tr(std::string_view key) const noexcept;
    [[nodiscard]] bool has_key(std::string_view key) const noexcept;

    /// Substitutes named placeholders like {hits}, {nome}, {cur}, {max}.
    [[nodiscard]] std::string format_tr(
        std::string_view key,
        std::span<const NamedFormatArg> args) const;

    [[nodiscard]] std::uint32_t missing_key_count() const noexcept { return missing_key_count_; }
    void reset_missing_key_count() noexcept { missing_key_count_ = 0u; }
    [[nodiscard]] std::size_t entry_count() const noexcept;

    /// Validates required keys, orphan keys (optional), duplicate keys, empty values, and placeholder consistency.
    [[nodiscard]] static std::expected<void, std::string> validate_csv(
        std::string_view csv_text,
        std::span<const std::string_view> required_keys = {},
        bool check_orphans = false,
        std::span<const std::pair<std::string_view, std::string_view>> expected_placeholders = {});

private:
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> locales_{};
    std::string active_locale_ = "pt-BR";
    mutable std::uint32_t missing_key_count_ = 0u;
    mutable std::string missing_scratch_{};
};

/// Returns the engine's built-in localization table loaded from assets/localization/strings.csv
/// (or minimal built-in fallback keys when assets are not on disk).
[[nodiscard]] LocalizationTable& default_localization() noexcept;

} // namespace umbra::ui
