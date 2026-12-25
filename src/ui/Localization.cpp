#include "umbra/ui/Localization.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace umbra::ui {

namespace {

[[nodiscard]] std::string_view trim_ascii(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1u);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1u);
    }
    return sv;
}

struct ParsedCsv {
    std::string header_locale{};
    std::vector<std::pair<std::string, std::string>> rows{};
};

/// RFC 4180 CSV parser supporting quoted fields with commas, CRLF, and escaped "" quotes.
[[nodiscard]] std::expected<std::vector<std::vector<std::string>>, std::string> parse_rfc4180_rows(
    std::string_view input) {
    // Strip optional UTF-8 BOM
    if (input.size() >= 3u &&
        static_cast<unsigned char>(input[0u]) == 0xEFu &&
        static_cast<unsigned char>(input[1u]) == 0xBBu &&
        static_cast<unsigned char>(input[2u]) == 0xBFu) {
        input.remove_prefix(3u);
    }

    std::vector<std::vector<std::string>> rows;
    std::size_t pos = 0u;
    const std::size_t len = input.size();

    while (pos < len) {
        // Skip completely blank lines
        if (input[pos] == '\r') {
            ++pos;
            if (pos < len && input[pos] == '\n') {
                ++pos;
            }
            continue;
        }
        if (input[pos] == '\n') {
            ++pos;
            continue;
        }

        std::vector<std::string> fields;
        for (;;) {
            std::string field;
            if (pos < len && input[pos] == '"') {
                ++pos; // opening quote
                bool closed = false;
                while (pos < len) {
                    const char ch = input[pos++];
                    if (ch == '"') {
                        if (pos < len && input[pos] == '"') {
                            field.push_back('"');
                            ++pos;
                        } else {
                            closed = true;
                            break;
                        }
                    } else {
                        field.push_back(ch);
                    }
                }
                if (!closed) {
                    return std::unexpected("ERR_INVALID_CSV_HEADER: unterminated quoted field in CSV");
                }
                // After closing quote, allow only comma, newline, or EOF
                if (pos < len && input[pos] != ',' && input[pos] != '\r' && input[pos] != '\n') {
                    return std::unexpected("ERR_INVALID_CSV_HEADER: unexpected character after closing quote");
                }
            } else {
                while (pos < len && input[pos] != ',' && input[pos] != '\r' && input[pos] != '\n') {
                    field.push_back(input[pos++]);
                }
            }

            fields.push_back(std::move(field));

            if (pos < len && input[pos] == ',') {
                ++pos;
                continue;
            }
            if (pos < len && input[pos] == '\r') {
                ++pos;
                if (pos < len && input[pos] == '\n') {
                    ++pos;
                }
            } else if (pos < len && input[pos] == '\n') {
                ++pos;
            }
            break;
        }
        rows.push_back(std::move(fields));
    }

    return rows;
}

[[nodiscard]] std::expected<ParsedCsv, std::string> parse_localization_csv(std::string_view csv_text) {
    auto raw_rows = parse_rfc4180_rows(csv_text);
    if (!raw_rows) {
        return std::unexpected(raw_rows.error());
    }
    if (raw_rows->empty()) {
        return std::unexpected("ERR_INVALID_CSV_HEADER: CSV is empty");
    }

    const std::vector<std::string>& header = (*raw_rows)[0u];
    if (header.size() < 2u) {
        return std::unexpected("ERR_INVALID_CSV_HEADER: header must contain at least 2 columns (chave,<locale>)");
    }
    const std::string_view col0 = trim_ascii(header[0u]);
    const std::string_view col1 = trim_ascii(header[1u]);
    if ((col0 != "chave" && col0 != "key") || col1.empty()) {
        return std::unexpected("ERR_INVALID_CSV_HEADER: expected header 'chave,<locale>' or 'key,<locale>'");
    }

    ParsedCsv parsed{};
    parsed.header_locale = std::string(col1);
    parsed.rows.reserve(raw_rows->size() > 1u ? (raw_rows->size() - 1u) : 0u);

    std::unordered_set<std::string> seen_keys;
    seen_keys.reserve(raw_rows->size());

    for (std::size_t r = 1u; r < raw_rows->size(); ++r) {
        const std::vector<std::string>& row = (*raw_rows)[r];
        if (row.empty()) {
            continue;
        }
        const std::string_view key_sv = trim_ascii(row[0u]);
        if (key_sv.empty()) {
            return std::unexpected("ERR_EMPTY_KEY: empty localization key on CSV row " + std::to_string(r + 1u));
        }
        std::string key(key_sv);
        if (!seen_keys.insert(key).second) {
            return std::unexpected("ERR_DUPLICATE_KEY: duplicate localization key '" + key + "'");
        }
        if (row.size() < 2u || row[1u].empty()) {
            return std::unexpected("ERR_EMPTY_VALUE: empty localization value for key '" + key + "'");
        }
        parsed.rows.emplace_back(std::move(key), row[1u]);
    }

    return parsed;
}

/// Extracts all `{name}` placeholders from text. Returns error on unclosed `{` or empty `{}`.
[[nodiscard]] std::expected<std::vector<std::string>, std::string> extract_placeholders(std::string_view text) {
    std::vector<std::string> out;
    std::size_t pos = 0u;
    while (pos < text.size()) {
        if (text[pos] == '{') {
            const std::size_t close = text.find('}', pos + 1u);
            if (close == std::string_view::npos) {
                return std::unexpected("ERR_PLACEHOLDER_MISMATCH: unclosed '{' placeholder");
            }
            const std::string_view name = text.substr(pos + 1u, close - pos - 1u);
            if (name.empty() || name.find('{') != std::string_view::npos) {
                return std::unexpected("ERR_PLACEHOLDER_MISMATCH: malformed placeholder token");
            }
            out.emplace_back(name);
            pos = close + 1u;
        } else if (text[pos] == '}') {
            return std::unexpected("ERR_PLACEHOLDER_MISMATCH: stray '}' without matching '{'");
        } else {
            ++pos;
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

void collect_expected_placeholders(std::string_view spec, std::vector<std::string>& out) {
    if (spec.find('{') != std::string_view::npos) {
        if (auto parsed = extract_placeholders(spec)) {
            for (std::string& name : *parsed) {
                out.push_back(std::move(name));
            }
        }
        return;
    }

    std::size_t pos = 0u;
    while (pos < spec.size()) {
        while (pos < spec.size() && (spec[pos] == ',' || spec[pos] == ' ' || spec[pos] == '\t' || spec[pos] == ';')) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < spec.size() && spec[pos] != ',' && spec[pos] != ' ' && spec[pos] != '\t' && spec[pos] != ';') {
            ++pos;
        }
        if (pos > start) {
            out.emplace_back(spec.substr(start, pos - start));
        }
    }
}

[[nodiscard]] std::string pseudo_localize_value(std::string_view base) {
    std::string body;
    body.reserve(base.size() * 2u + 16u);

    std::size_t pos = 0u;
    while (pos < base.size()) {
        if (base[pos] == '{') {
            const std::size_t close = base.find('}', pos + 1u);
            if (close != std::string_view::npos) {
                body.append(base.substr(pos, close - pos + 1u));
                pos = close + 1u;
                continue;
            }
        }

        const char ch = base[pos++];
        switch (ch) {
            case 'a': body.append("\xC3\xA1"); break; // á
            case 'e': body.append("\xC3\xA9"); break; // é
            case 'i': body.append("\xC3\xAD"); break; // í
            case 'o': body.append("\xC3\xB3"); break; // ó
            case 'u': body.append("\xC3\xBA"); break; // ú
            case 'A': body.append("\xC3\x81"); break; // Á
            case 'E': body.append("\xC3\x89"); break; // É
            case 'I': body.append("\xC3\x8D"); break; // Í
            case 'O': body.append("\xC3\x93"); break; // Ó
            case 'U': body.append("\xC3\x9A"); break; // Ú
            case 'c': body.append("\xC3\xA7"); break; // ç
            case 'C': body.append("\xC3\x87"); break; // Ç
            default:  body.push_back(ch); break;
        }
    }

    // Expand by ~40% with deterministic wrapper "[<text> ~~~...]" to stress UI wrapping and layout.
    const std::size_t pad_tildes = std::max<std::size_t>(3u, (base.size() * 4u + 5u) / 10u);
    std::string out;
    out.reserve(body.size() + pad_tildes + 4u);
    out.push_back('[');
    out.append(body);
    out.push_back(' ');
    out.append(pad_tildes, '~');
    out.push_back(']');
    return out;
}

[[nodiscard]] std::unordered_map<std::string, std::string> make_builtin_fallback_pt_br() {
    return {
        {"app.titulo", "Blood Song"},
        {"menu.principal.jogar", "Jogar"},
        {"menu.principal.selecionar", "Mapa de Fases"},
        {"menu.principal.opcoes", "Opções"},
        {"menu.principal.sair", "Sair"},
        {"menu.pausa.titulo", "Pausado"},
        {"menu.pausa.continuar", "Continuar"},
        {"menu.pausa.opcoes", "Opções"},
        {"menu.pausa.reiniciar", "Reiniciar"},
        {"menu.pausa.menu", "Menu Principal"},
        {"menu.opcoes.titulo", "Opções"},
        {"menu.opcoes.idioma", "Idioma: {idioma}"},
        {"menu.opcoes.toque_escala", "Escala de toque: {valor}"},
        {"menu.opcoes.toque_opacidade", "Opacidade de toque: {valor}"},
        {"menu.opcoes.toque_espelhado", "Modo canhoto: {estado}"},
        {"menu.opcoes.sangue", "Sangue: {modo}"},
        {"menu.opcoes.voltar", "Voltar"},
        {"menu.selecao.titulo", "Seleção de Fase"},
        {"menu.selecao.fase_item", "Fase {num} — {nome}"},
        {"menu.morte.titulo", "Você Caiu"},
        {"menu.vitoria.titulo", "Vitória"},
        {"menu.comum.confirmar", "Confirmar"},
        {"menu.comum.cancelar", "Cancelar"},
        {"menu.comum.avancar", "Avançar"},
        {"aviso.paisagem", "Gire o aparelho para o modo paisagem"},
        {"hud.hp_fmt", "HP {cur}/{max}"},
        {"hud.aura_fmt", "AURA {cur}/{max}"},
        {"hud.combo_fmt", "COMBO {hits}×"},
        {"hud.dodge_fmt", "ESQUIVA {count}"},
        {"hud.pocao", "Poção"},
        {"hud.pocao_fmt", "Poção {count}"},
        {"hud.slot_label", "Slot {num}"},
        {"hud.boss_default", "Chefão"},
        {"hud.boss_phase_fmt", "{nome} — Fase {fase}"},
        {"hud.victory", "Vitória"},
        {"hud.game_over", "Fim de Jogo"},
        {"hud.paused", "Pausado"},
        {"hud.roman.1", "I"},
        {"hud.roman.2", "II"},
        {"hud.roman.3", "III"},
        {"hud.roman.4", "IV"},
        {"toque.atacar", "Atacar"},
        {"toque.pular", "Pular"},
        {"toque.esquivar", "Esquivar"},
        {"toque.pocao", "Poção"},
        {"toque.pausa", "Pausa"},
        {"chefe.guardiao_floresta", "Guardião da Floresta"},
        {"dialogo.alaric.nome", "Alaric"},
        {"dialogo.alaric.intro.01", "Ação nenhuma me trará de volta, Lúcifer."}
    };
}

} // namespace

std::expected<void, std::string> LocalizationTable::load_csv_text(
    std::string_view csv_text,
    std::string_view locale_name) {
    auto parsed = parse_localization_csv(csv_text);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }

    std::unordered_map<std::string, std::string> entries;
    entries.reserve(parsed->rows.size());
    for (auto& kv : parsed->rows) {
        entries.emplace(std::move(kv.first), std::move(kv.second));
    }

    std::string target_locale = locale_name.empty() ? parsed->header_locale : std::string(locale_name);
    locales_[target_locale] = std::move(entries);
    active_locale_ = std::move(target_locale);
    return {};
}

std::expected<void, std::string> LocalizationTable::load_csv_file(
    const std::string& path,
    std::string_view locale_name) {
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        return std::unexpected("ERR_IO: failed to open localization CSV: " + path);
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    if (in.bad()) {
        return std::unexpected("ERR_IO: failed reading localization CSV: " + path);
    }
    return load_csv_text(buf.str(), locale_name);
}

LocalizationTable LocalizationTable::build_pseudo_locale(
    const LocalizationTable& base,
    std::string_view locale_name) {
    LocalizationTable pseudo{};
    std::unordered_map<std::string, std::string> out_entries;

    auto loc_it = base.locales_.find(base.active_locale_);
    if (loc_it == base.locales_.end() && !base.locales_.empty()) {
        loc_it = base.locales_.begin();
    }
    if (loc_it != base.locales_.end()) {
        out_entries.reserve(loc_it->second.size());
        for (const auto& kv : loc_it->second) {
            out_entries.emplace(kv.first, pseudo_localize_value(kv.second));
        }
    }

    std::string loc_str = locale_name.empty() ? std::string("qps-PLOC") : std::string(locale_name);
    pseudo.register_locale(loc_str, std::move(out_entries));
    (void)pseudo.set_locale(loc_str);
    return pseudo;
}

void LocalizationTable::register_locale(
    std::string locale_name,
    std::unordered_map<std::string, std::string> entries) {
    const bool make_active = locales_.find(active_locale_) == locales_.end();
    auto [it, inserted] = locales_.insert_or_assign(std::move(locale_name), std::move(entries));
    (void)inserted;
    if (make_active) {
        active_locale_ = it->first;
    }
}

bool LocalizationTable::set_locale(std::string_view locale_name) noexcept {
    try {
        const std::string key(locale_name);
        if (locales_.find(key) == locales_.end()) {
            return false;
        }
        active_locale_ = key;
        return true;
    } catch (...) {
        return false;
    }
}

std::string_view LocalizationTable::tr(std::string_view key) const noexcept {
    try {
        const auto loc_it = locales_.find(active_locale_);
        if (loc_it != locales_.end()) {
            const auto entry_it = loc_it->second.find(std::string(key));
            if (entry_it != loc_it->second.end()) {
                return entry_it->second;
            }
        }
        ++missing_key_count_;
        missing_scratch_.assign("[MISSING:");
        missing_scratch_.append(key);
        missing_scratch_.push_back(']');
        return missing_scratch_;
    } catch (...) {
        ++missing_key_count_;
        return "[MISSING]";
    }
}

bool LocalizationTable::has_key(std::string_view key) const noexcept {
    try {
        const auto loc_it = locales_.find(active_locale_);
        if (loc_it == locales_.end()) {
            return false;
        }
        return loc_it->second.find(std::string(key)) != loc_it->second.end();
    } catch (...) {
        return false;
    }
}

std::string LocalizationTable::format_tr(
    std::string_view key,
    std::span<const NamedFormatArg> args) const {
    const std::string_view tmpl = tr(key);
    std::string out;
    out.reserve(tmpl.size() + 16u);

    std::size_t pos = 0u;
    while (pos < tmpl.size()) {
        if (tmpl[pos] == '{') {
            const std::size_t close = tmpl.find('}', pos + 1u);
            if (close != std::string_view::npos) {
                const std::string_view name = tmpl.substr(pos + 1u, close - pos - 1u);
                bool replaced = false;
                for (const NamedFormatArg& arg : args) {
                    if (arg.name == name) {
                        out.append(arg.value);
                        replaced = true;
                        break;
                    }
                }
                if (!replaced) {
                    out.append(tmpl.substr(pos, close - pos + 1u));
                }
                pos = close + 1u;
                continue;
            }
        }
        out.push_back(tmpl[pos++]);
    }

    return out;
}

std::size_t LocalizationTable::entry_count() const noexcept {
    const auto loc_it = locales_.find(active_locale_);
    return loc_it != locales_.end() ? loc_it->second.size() : 0u;
}

std::expected<void, std::string> LocalizationTable::validate_csv(
    std::string_view csv_text,
    std::span<const std::string_view> required_keys,
    bool check_orphans,
    std::span<const std::pair<std::string_view, std::string_view>> expected_placeholders) {
    auto parsed = parse_localization_csv(csv_text);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }

    std::unordered_map<std::string, std::string> table;
    table.reserve(parsed->rows.size());
    for (const auto& kv : parsed->rows) {
        // Also validate well-formed placeholder braces across all entries
        if (auto ph = extract_placeholders(kv.second); !ph) {
            return std::unexpected(ph.error() + " in key '" + kv.first + "'");
        }
        table.emplace(kv.first, kv.second);
    }

    std::unordered_set<std::string> required_set;
    required_set.reserve(required_keys.size());
    for (std::string_view rk : required_keys) {
        std::string key_str(rk);
        if (table.find(key_str) == table.end()) {
            return std::unexpected("ERR_MISSING_KEY: required localization key missing: '" + key_str + "'");
        }
        required_set.insert(std::move(key_str));
    }

    if (check_orphans) {
        for (const auto& kv : parsed->rows) {
            if (required_set.find(kv.first) == required_set.end()) {
                return std::unexpected("ERR_ORPHAN_KEY: orphan localization key not in required list: '" + kv.first + "'");
            }
        }
    }

    if (!expected_placeholders.empty()) {
        std::unordered_map<std::string, std::vector<std::string>> expected_map;
        for (const auto& entry : expected_placeholders) {
            std::string key_str(entry.first);
            collect_expected_placeholders(entry.second, expected_map[std::move(key_str)]);
        }

        for (auto& kv : expected_map) {
            const auto it = table.find(kv.first);
            if (it == table.end()) {
                return std::unexpected("ERR_MISSING_KEY: placeholder check references missing key '" + kv.first + "'");
            }
            auto actual_ph = extract_placeholders(it->second);
            if (!actual_ph) {
                return std::unexpected(actual_ph.error());
            }
            std::vector<std::string>& exp_ph = kv.second;
            std::sort(exp_ph.begin(), exp_ph.end());
            exp_ph.erase(std::unique(exp_ph.begin(), exp_ph.end()), exp_ph.end());
            if (*actual_ph != exp_ph) {
                return std::unexpected("ERR_PLACEHOLDER_MISMATCH: placeholder mismatch on key '" + kv.first + "'");
            }
        }
    }

    return {};
}

LocalizationTable& default_localization() noexcept {
    static LocalizationTable s_table = []() {
        LocalizationTable table;
        constexpr std::array<const char*, 3u> kCandidates = {
            "assets/localization/strings.csv",
            "../assets/localization/strings.csv",
            "../../assets/localization/strings.csv"
        };
        bool loaded = false;
        for (const char* candidate : kCandidates) {
            if (auto res = table.load_csv_file(candidate, "pt-BR"); res.has_value()) {
                loaded = true;
                break;
            }
        }
        if (!loaded) {
            table.register_locale("pt-BR", make_builtin_fallback_pt_br());
            (void)table.set_locale("pt-BR");
        }
        return table;
    }();
    return s_table;
}

} // namespace umbra::ui
