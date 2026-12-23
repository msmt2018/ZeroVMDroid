#include "zerodroid/userspace_engine/guest_property_contexts.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <utility>

namespace zerodroid::userspace {
namespace {

bool contains_whitespace_or_control(const std::string& value) noexcept {
    for (const char raw_character : value) {
        const auto character = static_cast<unsigned char>(raw_character);
        if (character <= 0x20U || character == 0x7fU) {
            return true;
        }
    }
    return false;
}

bool valid_utf8(const std::string& value) noexcept {
    std::size_t index = 0U;
    while (index < value.size()) {
        const auto first = static_cast<unsigned char>(value[index]);
        if (first <= 0x7fU) {
            ++index;
            continue;
        }

        std::size_t continuation_count = 0U;
        std::uint32_t code_point = 0U;
        if (first >= 0xc2U && first <= 0xdfU) {
            continuation_count = 1U;
            code_point = static_cast<std::uint32_t>(first & 0x1fU);
        } else if (first >= 0xe0U && first <= 0xefU) {
            continuation_count = 2U;
            code_point = static_cast<std::uint32_t>(first & 0x0fU);
        } else if (first >= 0xf0U && first <= 0xf4U) {
            continuation_count = 3U;
            code_point = static_cast<std::uint32_t>(first & 0x07U);
        } else {
            return false;
        }

        if (continuation_count > value.size() - index - 1U) {
            return false;
        }
        for (std::size_t offset = 1U; offset <= continuation_count; ++offset) {
            const auto continuation =
                static_cast<unsigned char>(value[index + offset]);
            if ((continuation & 0xc0U) != 0x80U) {
                return false;
            }
            code_point = (code_point << 6U) |
                static_cast<std::uint32_t>(continuation & 0x3fU);
        }
        if ((continuation_count == 1U && code_point < 0x80U) ||
            (continuation_count == 2U && code_point < 0x800U) ||
            (continuation_count == 3U && code_point < 0x10000U) ||
            (code_point >= 0xd800U && code_point <= 0xdfffU) ||
            code_point > 0x10ffffU) {
            return false;
        }
        index += continuation_count + 1U;
    }
    return true;
}

bool valid_property_pattern(
    const std::string& value,
    const std::size_t maximum_bytes) noexcept {
    if (value.empty() || value.size() > maximum_bytes ||
        value.find('\0') != std::string::npos ||
        contains_whitespace_or_control(value)) {
        return false;
    }
    for (const char raw_character : value) {
        const auto character = static_cast<unsigned char>(raw_character);
        const bool alpha_numeric =
            (character >= static_cast<unsigned char>('a') &&
             character <= static_cast<unsigned char>('z')) ||
            (character >= static_cast<unsigned char>('A') &&
             character <= static_cast<unsigned char>('Z')) ||
            (character >= static_cast<unsigned char>('0') &&
             character <= static_cast<unsigned char>('9'));
        if (!alpha_numeric && character != static_cast<unsigned char>('.') &&
            character != static_cast<unsigned char>('_') &&
            character != static_cast<unsigned char>('-') &&
            character != static_cast<unsigned char>('
}

bool valid_security_context(
    const std::string& value,
    const std::size_t maximum_bytes) noexcept {
    if (value.empty() || value.size() > maximum_bytes ||
        value.find('\0') != std::string::npos ||
        contains_whitespace_or_control(value)) {
        return false;
    }

    for (const char raw_character : value) {
        if (static_cast<unsigned char>(raw_character) > 0x7eU) {
            return false;
        }
    }

    std::size_t separators = 0U;
    std::size_t component_start = 0U;
    for (std::size_t index = 0U; index <= value.size(); ++index) {
        if (index == value.size() || value[index] == ':') {
            if (index == component_start) {
                return false;
            }
            ++separators;
            component_start = index + 1U;
        }
    }
    return separators >= 4U;
}

std::vector<std::string> tokenize(const std::string& line) {
    std::istringstream stream(line);
    stream.imbue(std::locale::classic());
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) {
        tokens.push_back(std::move(token));
    }
    return tokens;
}

std::optional<GuestPropertyValueType> parse_value_type(const std::string& token) {
    if (token == "string") {
        return GuestPropertyValueType::String;
    }
    if (token == "bool") {
        return GuestPropertyValueType::Boolean;
    }
    if (token == "int") {
        return GuestPropertyValueType::Integer;
    }
    if (token == "uint") {
        return GuestPropertyValueType::UnsignedInteger;
    }
    if (token == "double") {
        return GuestPropertyValueType::Double;
    }
    if (token == "size") {
        return GuestPropertyValueType::Size;
    }
    if (token == "enum") {
        return GuestPropertyValueType::Enum;
    }
    return std::nullopt;
}

bool valid_signed_integer(const std::string& value) {
    if (value.empty()) {
        return false;
    }
    std::istringstream stream(value);
    stream.imbue(std::locale::classic());
    stream >> std::noskipws;
    std::int64_t parsed = 0;
    stream >> parsed;
    return stream && stream.peek() == std::char_traits<char>::eof();
}

bool valid_unsigned_integer(const std::string& value) {
    if (value.empty() || value.front() == '-') {
        return false;
    }
    std::istringstream stream(value);
    stream.imbue(std::locale::classic());
    stream >> std::noskipws;
    std::uint64_t parsed = 0U;
    stream >> parsed;
    return stream && stream.peek() == std::char_traits<char>::eof();
}

bool valid_size(const std::string& value) {
    if (value.empty() || value.front() == '-') {
        return false;
    }
    std::size_t digits = 0U;
    while (digits < value.size() && value[digits] >= '0' && value[digits] <= '9') {
        ++digits;
    }
    if (digits == 0U) {
        return false;
    }
    if (digits == value.size()) {
        return valid_unsigned_integer(value);
    }
    if (digits + 1U != value.size()) {
        return false;
    }
    const char suffix = value[digits];
    if (suffix != 'K' && suffix != 'M' && suffix != 'G' &&
        suffix != 'T' && suffix != 'P') {
        return false;
    }
    return valid_unsigned_integer(value.substr(0U, digits));
}

bool valid_double(const std::string& value) {
    if (value.empty() || contains_whitespace_or_control(value)) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(value.c_str(), &end);
    return errno != ERANGE && end == value.c_str() + value.size() &&
        end != value.c_str() && std::isfinite(parsed);
}

EngineResult<bool> validate_entry_value(
    const GuestPropertyContextEntry& entry,
    const std::string& value) {
    if (value.find('\0') != std::string::npos) {
        return EngineResult<bool>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property value contains a NUL byte");
    }
    if (!entry.value_type.has_value()) {
        return EngineResult<bool>::success(true);
    }

    bool valid = false;
    switch (*entry.value_type) {
        case GuestPropertyValueType::String:
            valid = valid_utf8(value);
            break;
        case GuestPropertyValueType::Boolean:
            valid = value == "true" || value == "false" ||
                value == "1" || value == "0";
            break;
        case GuestPropertyValueType::Integer:
            valid = valid_signed_integer(value);
            break;
        case GuestPropertyValueType::UnsignedInteger:
            valid = valid_unsigned_integer(value);
            break;
        case GuestPropertyValueType::Double:
            valid = valid_double(value);
            break;
        case GuestPropertyValueType::Size:
            valid = valid_size(value);
            break;
        case GuestPropertyValueType::Enum:
            valid = !value.empty() && valid_utf8(value) &&
                !contains_whitespace_or_control(value);
            break;
    }

    if (!valid) {
        return EngineResult<bool>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property value does not satisfy its property_contexts type");
    }
    return EngineResult<bool>::success(true);
}

}  // namespace

GuestPropertyContexts::GuestPropertyContexts(
    std::vector<GuestPropertyContextEntry> entries)
    : entries_(std::move(entries)) {}

EngineResult<GuestPropertyContexts> GuestPropertyContexts::parse(
    const std::string_view contents,
    const GuestPropertyContextParserOptions options) {
    if (options.maximum_file_bytes == 0U ||
        options.maximum_entries == 0U ||
        options.maximum_line_bytes == 0U ||
        options.maximum_property_name_bytes == 0U ||
        options.maximum_context_bytes == 0U ||
        contents.size() > options.maximum_file_bytes) {
        return EngineResult<GuestPropertyContexts>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property_contexts input or parser limits are invalid");
    }

    std::vector<GuestPropertyContextEntry> entries;
    std::size_t line_number = 0U;
    std::size_t offset = 0U;
    while (offset < contents.size()) {
        const std::size_t line_end = contents.find('\n', offset);
        const std::size_t actual_end =
            line_end == std::string_view::npos ? contents.size() : line_end;
        std::string line(contents.substr(offset, actual_end - offset));
        ++line_number;
        offset = line_end == std::string_view::npos ? contents.size() : line_end + 1U;

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.size() > options.maximum_line_bytes) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts line " + std::to_string(line_number) +
                    " exceeds the configured limit");
        }

        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) {
            line.resize(comment);
        }
        const std::vector<std::string> tokens = tokenize(line);
        if (tokens.empty()) {
            continue;
        }
        if (tokens.size() < 2U || tokens.size() > 4U) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts line " + std::to_string(line_number) +
                    " must contain property, context, optional exact, and optional type");
        }
        if (entries.size() >= options.maximum_entries) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::ResourceExhausted,
                "Guest property_contexts entry limit exceeded");
        }

        GuestPropertyContextEntry entry{};
        entry.property_name = tokens[0U];
        entry.security_context = tokens[1U];
        if (!valid_property_pattern(
                entry.property_name, options.maximum_property_name_bytes) ||
            !valid_security_context(
                entry.security_context, options.maximum_context_bytes)) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts line " + std::to_string(line_number) +
                    " has an invalid property pattern or security context");
        }

        std::optional<std::string> type_token;
        if (tokens.size() >= 3U) {
            if (tokens[2U] == "exact") {
                entry.match = GuestPropertyContextMatch::Exact;
                if (tokens.size() == 4U) {
                    type_token = tokens[3U];
                }
            } else if (tokens[2U] == "prefix") {
                entry.match = GuestPropertyContextMatch::Prefix;
                if (tokens.size() == 4U) {
                    type_token = tokens[3U];
                }
            } else {
                entry.match = GuestPropertyContextMatch::Prefix;
                type_token = tokens[2U];
                if (tokens.size() != 3U) {
                    return EngineResult<GuestPropertyContexts>::failure(
                        EngineErrorCode::InvalidArgument,
                        "Guest property_contexts type must follow the optional exact/prefix marker");
                }
            }
        }

        if (type_token.has_value()) {
            const auto value_type = parse_value_type(*type_token);
            if (!value_type.has_value()) {
                return EngineResult<GuestPropertyContexts>::failure(
                    EngineErrorCode::InvalidArgument,
                    "Guest property_contexts line " + std::to_string(line_number) +
                        " declares an unsupported property value type");
            }
            entry.value_type = value_type;
        }

        const auto duplicate = std::find_if(
            entries.begin(), entries.end(), [&entry](const GuestPropertyContextEntry& existing) {
                return existing.property_name == entry.property_name &&
                    existing.match == entry.match;
            });
        if (duplicate != entries.end()) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts contains a duplicate exact/prefix rule");
        }
        entries.push_back(std::move(entry));
    }

    return EngineResult<GuestPropertyContexts>::success(
        GuestPropertyContexts(std::move(entries)));
}

EngineResult<GuestPropertyContexts> GuestPropertyContexts::parse_partitions(
    const std::vector<GuestPropertyContextPartitionFile>& partition_files,
    const GuestPropertyContextParserOptions options) {
    if (partition_files.empty() || options.maximum_file_bytes == 0U) {
        return EngineResult<GuestPropertyContexts>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property_contexts partition input is empty or limits are invalid");
    }

    std::vector<const GuestPropertyContextPartitionFile*> ordered;
    ordered.reserve(partition_files.size());
    for (const GuestPropertyContextPartitionFile& file : partition_files) {
        if (static_cast<std::uint8_t>(file.partition) >
            static_cast<std::uint8_t>(GuestPropertyContextPartition::Odm)) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts contains an unknown partition identifier");
        }
        ordered.push_back(&file);
    }
    std::sort(
        ordered.begin(),
        ordered.end(),
        [](const GuestPropertyContextPartitionFile* left,
           const GuestPropertyContextPartitionFile* right) {
            return static_cast<std::uint8_t>(left->partition) <
                static_cast<std::uint8_t>(right->partition);
        });

    for (std::size_t index = 1U; index < ordered.size(); ++index) {
        if (ordered[index - 1U]->partition == ordered[index]->partition) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts contains more than one file for a partition");
        }
    }

    std::string combined;
    for (const GuestPropertyContextPartitionFile* file : ordered) {
        if (file->contents.size() > options.maximum_file_bytes - combined.size()) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::ResourceExhausted,
                "Combined Guest property_contexts partition files exceed the configured limit");
        }
        if (!file->contents.empty()) {
            combined.append(file->contents.data(), file->contents.size());
        }
        if (!combined.empty() && combined.back() != '\n') {
            if (combined.size() >= options.maximum_file_bytes) {
                return EngineResult<GuestPropertyContexts>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Combined Guest property_contexts partition files exceed the configured limit");
            }
            combined.push_back('\n');
        }
    }

    return parse(combined, options);
}

EngineResult<GuestPropertyContextEntry> GuestPropertyContexts::resolve(
    const std::string& property_name) const {
    if (property_name.empty() || property_name.find('\0') != std::string::npos) {
        return EngineResult<GuestPropertyContextEntry>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property name is empty or contains a NUL byte");
    }

    const GuestPropertyContextEntry* best_prefix = nullptr;
    for (const GuestPropertyContextEntry& entry : entries_) {
        if (entry.match == GuestPropertyContextMatch::Exact) {
            if (entry.property_name == property_name) {
                return EngineResult<GuestPropertyContextEntry>::success(entry);
            }
            continue;
        }
        if (property_name.compare(0U, entry.property_name.size(), entry.property_name) == 0 &&
            (best_prefix == nullptr ||
             entry.property_name.size() > best_prefix->property_name.size())) {
            best_prefix = &entry;
        }
    }

    if (best_prefix != nullptr) {
        return EngineResult<GuestPropertyContextEntry>::success(*best_prefix);
    }
    return EngineResult<GuestPropertyContextEntry>::failure(
        EngineErrorCode::FileNotFound,
        "Guest property has no matching property_contexts entry");
}

EngineResult<bool> GuestPropertyContexts::validate_value(
    const std::string& property_name,
    const std::string& value) const {
    const auto entry = resolve(property_name);
    if (!entry.ok()) {
        return EngineResult<bool>::failure(entry.error.code, entry.error.message);
    }
    return validate_entry_value(entry.value, value);
}

const std::vector<GuestPropertyContextEntry>&
GuestPropertyContexts::entries() const noexcept {
    return entries_;
}

}  // namespace zerodroid::userspace
)) {
            return false;
        }
    }
    return true;
}

bool valid_security_context(
    const std::string& value,
    const std::size_t maximum_bytes) noexcept {
    if (value.empty() || value.size() > maximum_bytes ||
        value.find('\0') != std::string::npos ||
        contains_whitespace_or_control(value)) {
        return false;
    }

    for (const char raw_character : value) {
        if (static_cast<unsigned char>(raw_character) > 0x7eU) {
            return false;
        }
    }

    std::size_t separators = 0U;
    std::size_t component_start = 0U;
    for (std::size_t index = 0U; index <= value.size(); ++index) {
        if (index == value.size() || value[index] == ':') {
            if (index == component_start) {
                return false;
            }
            ++separators;
            component_start = index + 1U;
        }
    }
    return separators >= 4U;
}

std::vector<std::string> tokenize(const std::string& line) {
    std::istringstream stream(line);
    stream.imbue(std::locale::classic());
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) {
        tokens.push_back(std::move(token));
    }
    return tokens;
}

std::optional<GuestPropertyValueType> parse_value_type(const std::string& token) {
    if (token == "string") {
        return GuestPropertyValueType::String;
    }
    if (token == "bool") {
        return GuestPropertyValueType::Boolean;
    }
    if (token == "int") {
        return GuestPropertyValueType::Integer;
    }
    if (token == "uint") {
        return GuestPropertyValueType::UnsignedInteger;
    }
    if (token == "double") {
        return GuestPropertyValueType::Double;
    }
    if (token == "size") {
        return GuestPropertyValueType::Size;
    }
    if (token == "enum") {
        return GuestPropertyValueType::Enum;
    }
    return std::nullopt;
}

bool valid_signed_integer(const std::string& value) {
    if (value.empty()) {
        return false;
    }
    std::istringstream stream(value);
    stream.imbue(std::locale::classic());
    stream >> std::noskipws;
    std::int64_t parsed = 0;
    stream >> parsed;
    return stream && stream.peek() == std::char_traits<char>::eof();
}

bool valid_unsigned_integer(const std::string& value) {
    if (value.empty() || value.front() == '-') {
        return false;
    }
    std::istringstream stream(value);
    stream.imbue(std::locale::classic());
    stream >> std::noskipws;
    std::uint64_t parsed = 0U;
    stream >> parsed;
    return stream && stream.peek() == std::char_traits<char>::eof();
}

bool valid_size(const std::string& value) {
    if (value.empty() || value.front() == '-') {
        return false;
    }
    std::size_t digits = 0U;
    while (digits < value.size() && value[digits] >= '0' && value[digits] <= '9') {
        ++digits;
    }
    if (digits == 0U) {
        return false;
    }
    if (digits == value.size()) {
        return valid_unsigned_integer(value);
    }
    if (digits + 1U != value.size()) {
        return false;
    }
    const char suffix = value[digits];
    if (suffix != 'K' && suffix != 'M' && suffix != 'G' &&
        suffix != 'T' && suffix != 'P') {
        return false;
    }
    return valid_unsigned_integer(value.substr(0U, digits));
}

bool valid_double(const std::string& value) {
    if (value.empty() || contains_whitespace_or_control(value)) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(value.c_str(), &end);
    return errno != ERANGE && end == value.c_str() + value.size() &&
        end != value.c_str() && std::isfinite(parsed);
}

EngineResult<bool> validate_entry_value(
    const GuestPropertyContextEntry& entry,
    const std::string& value) {
    if (value.find('\0') != std::string::npos) {
        return EngineResult<bool>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property value contains a NUL byte");
    }
    if (!entry.value_type.has_value()) {
        return EngineResult<bool>::success(true);
    }

    bool valid = false;
    switch (*entry.value_type) {
        case GuestPropertyValueType::String:
            valid = valid_utf8(value);
            break;
        case GuestPropertyValueType::Boolean:
            valid = value == "true" || value == "false" ||
                value == "1" || value == "0";
            break;
        case GuestPropertyValueType::Integer:
            valid = valid_signed_integer(value);
            break;
        case GuestPropertyValueType::UnsignedInteger:
            valid = valid_unsigned_integer(value);
            break;
        case GuestPropertyValueType::Double:
            valid = valid_double(value);
            break;
        case GuestPropertyValueType::Size:
            valid = valid_size(value);
            break;
        case GuestPropertyValueType::Enum:
            valid = !value.empty() && valid_utf8(value) &&
                !contains_whitespace_or_control(value);
            break;
    }

    if (!valid) {
        return EngineResult<bool>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property value does not satisfy its property_contexts type");
    }
    return EngineResult<bool>::success(true);
}

}  // namespace

GuestPropertyContexts::GuestPropertyContexts(
    std::vector<GuestPropertyContextEntry> entries)
    : entries_(std::move(entries)) {}

EngineResult<GuestPropertyContexts> GuestPropertyContexts::parse(
    const std::string_view contents,
    const GuestPropertyContextParserOptions options) {
    if (options.maximum_file_bytes == 0U ||
        options.maximum_entries == 0U ||
        options.maximum_line_bytes == 0U ||
        options.maximum_property_name_bytes == 0U ||
        options.maximum_context_bytes == 0U ||
        contents.size() > options.maximum_file_bytes) {
        return EngineResult<GuestPropertyContexts>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property_contexts input or parser limits are invalid");
    }

    std::vector<GuestPropertyContextEntry> entries;
    std::size_t line_number = 0U;
    std::size_t offset = 0U;
    while (offset < contents.size()) {
        const std::size_t line_end = contents.find('\n', offset);
        const std::size_t actual_end =
            line_end == std::string_view::npos ? contents.size() : line_end;
        std::string line(contents.substr(offset, actual_end - offset));
        ++line_number;
        offset = line_end == std::string_view::npos ? contents.size() : line_end + 1U;

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.size() > options.maximum_line_bytes) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts line " + std::to_string(line_number) +
                    " exceeds the configured limit");
        }

        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) {
            line.resize(comment);
        }
        const std::vector<std::string> tokens = tokenize(line);
        if (tokens.empty()) {
            continue;
        }
        if (tokens.size() < 2U || tokens.size() > 4U) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts line " + std::to_string(line_number) +
                    " must contain property, context, optional exact, and optional type");
        }
        if (entries.size() >= options.maximum_entries) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::ResourceExhausted,
                "Guest property_contexts entry limit exceeded");
        }

        GuestPropertyContextEntry entry{};
        entry.property_name = tokens[0U];
        entry.security_context = tokens[1U];
        if (!valid_property_pattern(
                entry.property_name, options.maximum_property_name_bytes) ||
            !valid_security_context(
                entry.security_context, options.maximum_context_bytes)) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts line " + std::to_string(line_number) +
                    " has an invalid property pattern or security context");
        }

        std::optional<std::string> type_token;
        if (tokens.size() >= 3U) {
            if (tokens[2U] == "exact") {
                entry.match = GuestPropertyContextMatch::Exact;
                if (tokens.size() == 4U) {
                    type_token = tokens[3U];
                }
            } else if (tokens[2U] == "prefix") {
                entry.match = GuestPropertyContextMatch::Prefix;
                if (tokens.size() == 4U) {
                    type_token = tokens[3U];
                }
            } else {
                entry.match = GuestPropertyContextMatch::Prefix;
                type_token = tokens[2U];
                if (tokens.size() != 3U) {
                    return EngineResult<GuestPropertyContexts>::failure(
                        EngineErrorCode::InvalidArgument,
                        "Guest property_contexts type must follow the optional exact/prefix marker");
                }
            }
        }

        if (type_token.has_value()) {
            const auto value_type = parse_value_type(*type_token);
            if (!value_type.has_value()) {
                return EngineResult<GuestPropertyContexts>::failure(
                    EngineErrorCode::InvalidArgument,
                    "Guest property_contexts line " + std::to_string(line_number) +
                        " declares an unsupported property value type");
            }
            entry.value_type = value_type;
        }

        const auto duplicate = std::find_if(
            entries.begin(), entries.end(), [&entry](const GuestPropertyContextEntry& existing) {
                return existing.property_name == entry.property_name &&
                    existing.match == entry.match;
            });
        if (duplicate != entries.end()) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts contains a duplicate exact/prefix rule");
        }
        entries.push_back(std::move(entry));
    }

    return EngineResult<GuestPropertyContexts>::success(
        GuestPropertyContexts(std::move(entries)));
}

EngineResult<GuestPropertyContexts> GuestPropertyContexts::parse_partitions(
    const std::vector<GuestPropertyContextPartitionFile>& partition_files,
    const GuestPropertyContextParserOptions options) {
    if (partition_files.empty() || options.maximum_file_bytes == 0U) {
        return EngineResult<GuestPropertyContexts>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property_contexts partition input is empty or limits are invalid");
    }

    std::vector<const GuestPropertyContextPartitionFile*> ordered;
    ordered.reserve(partition_files.size());
    for (const GuestPropertyContextPartitionFile& file : partition_files) {
        if (static_cast<std::uint8_t>(file.partition) >
            static_cast<std::uint8_t>(GuestPropertyContextPartition::Odm)) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts contains an unknown partition identifier");
        }
        ordered.push_back(&file);
    }
    std::sort(
        ordered.begin(),
        ordered.end(),
        [](const GuestPropertyContextPartitionFile* left,
           const GuestPropertyContextPartitionFile* right) {
            return static_cast<std::uint8_t>(left->partition) <
                static_cast<std::uint8_t>(right->partition);
        });

    for (std::size_t index = 1U; index < ordered.size(); ++index) {
        if (ordered[index - 1U]->partition == ordered[index]->partition) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property_contexts contains more than one file for a partition");
        }
    }

    std::string combined;
    for (const GuestPropertyContextPartitionFile* file : ordered) {
        if (file->contents.size() > options.maximum_file_bytes - combined.size()) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::ResourceExhausted,
                "Combined Guest property_contexts partition files exceed the configured limit");
        }
        if (!file->contents.empty()) {
            combined.append(file->contents.data(), file->contents.size());
        }
        if (!combined.empty() && combined.back() != '\n') {
            if (combined.size() >= options.maximum_file_bytes) {
                return EngineResult<GuestPropertyContexts>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Combined Guest property_contexts partition files exceed the configured limit");
            }
            combined.push_back('\n');
        }
    }

    return parse(combined, options);
}

EngineResult<GuestPropertyContextEntry> GuestPropertyContexts::resolve(
    const std::string& property_name) const {
    if (property_name.empty() || property_name.find('\0') != std::string::npos) {
        return EngineResult<GuestPropertyContextEntry>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property name is empty or contains a NUL byte");
    }

    const GuestPropertyContextEntry* best_prefix = nullptr;
    for (const GuestPropertyContextEntry& entry : entries_) {
        if (entry.match == GuestPropertyContextMatch::Exact) {
            if (entry.property_name == property_name) {
                return EngineResult<GuestPropertyContextEntry>::success(entry);
            }
            continue;
        }
        if (property_name.compare(0U, entry.property_name.size(), entry.property_name) == 0 &&
            (best_prefix == nullptr ||
             entry.property_name.size() > best_prefix->property_name.size())) {
            best_prefix = &entry;
        }
    }

    if (best_prefix != nullptr) {
        return EngineResult<GuestPropertyContextEntry>::success(*best_prefix);
    }
    return EngineResult<GuestPropertyContextEntry>::failure(
        EngineErrorCode::FileNotFound,
        "Guest property has no matching property_contexts entry");
}

EngineResult<bool> GuestPropertyContexts::validate_value(
    const std::string& property_name,
    const std::string& value) const {
    const auto entry = resolve(property_name);
    if (!entry.ok()) {
        return EngineResult<bool>::failure(entry.error.code, entry.error.message);
    }
    return validate_entry_value(entry.value, value);
}

const std::vector<GuestPropertyContextEntry>&
GuestPropertyContexts::entries() const noexcept {
    return entries_;
}

}  // namespace zerodroid::userspace
