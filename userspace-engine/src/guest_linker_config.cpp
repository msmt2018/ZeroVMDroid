#include "zerodroid/userspace_engine/guest_linker_config.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace zerodroid::userspace {
namespace {

using Properties = std::map<std::string, std::string>;

std::string trim(std::string value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1U);
}

bool valid_vndk_version(const std::string& value) {
    if (value.empty() || value == "current") {
        return true;
    }
    if (value.size() > 16U) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return character >= static_cast<unsigned char>('0') &&
            character <= static_cast<unsigned char>('9');
    });
}

void replace_token(std::string& value, const std::string& token,
                   const std::string& replacement) {
    std::size_t position = value.find(token);
    while (position != std::string::npos) {
        value.replace(position, token.size(), replacement);
        position = value.find(token, position + replacement.size());
    }
}

std::vector<std::string> split(const std::string& value, char delimiter) {
    std::vector<std::string> result;
    std::size_t begin = 0U;
    while (begin <= value.size()) {
        const std::size_t end = value.find(delimiter, begin);
        const std::size_t limit = end == std::string::npos ? value.size() : end;
        result.push_back(trim(value.substr(begin, limit - begin)));
        if (end == std::string::npos) break;
        begin = end + 1U;
    }
    return result;
}

bool valid_name(const std::string& value) {
    return !value.empty() && value.size() <= 128U &&
        std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        });
}

bool valid_library(const std::string& value) {
    return !value.empty() && value.size() <= 255U &&
        value.find('/') == std::string::npos &&
        value.find('\\') == std::string::npos &&
        value.find('\0') == std::string::npos &&
        value != "." && value != "..";
}

bool valid_absolute_path(const std::string& value) {
    if (value.empty() || value.front() != '/' || value.size() > 4096U ||
        value.find('\0') != std::string::npos) return false;
    if (value == "/") return true;
    std::size_t begin = 1U;
    while (begin < value.size()) {
        const std::size_t slash = value.find('/', begin);
        const std::size_t end = slash == std::string::npos ? value.size() : slash;
        if (end == begin) return false;
        const std::string component = value.substr(begin, end - begin);
        if (component == "." || component == "..") return false;
        if (slash == std::string::npos) return true;
        begin = slash + 1U;
        if (begin == value.size()) return false;
    }
    return false;
}

EngineResult<std::map<std::string, Properties>> parse_sections(
    const std::string& contents,
    std::map<std::string, std::string>& mappings,
    const GuestLinkerConfigOptions& options) {
    if (contents.size() > options.maximum_config_bytes) {
        return EngineResult<std::map<std::string, Properties>>::failure(
            EngineErrorCode::ResourceExhausted, "Bionic linker config exceeds byte limit");
    }
    std::map<std::string, Properties> sections;
    Properties global;
    std::string current_section;
    std::size_t line_count = 0U;
    std::size_t property_count = 0U;
    std::size_t offset = 0U;
    while (offset <= contents.size()) {
        const std::size_t newline = contents.find('\n', offset);
        const std::size_t end = newline == std::string::npos ? contents.size() : newline;
        std::string line = trim(contents.substr(offset, end - offset));
        ++line_count;
        if (line_count > options.maximum_lines) {
            return EngineResult<std::map<std::string, Properties>>::failure(
                EngineErrorCode::ResourceExhausted, "Bionic linker config exceeds line limit");
        }
        if (!line.empty() && line.front() != '#' && line.front() != ';') {
            if (line.front() == '[') {
                if (line.size() < 3U || line.back() != ']') {
                    return EngineResult<std::map<std::string, Properties>>::failure(
                        EngineErrorCode::InvalidArgument, "malformed Bionic linker config section");
                }
                current_section = trim(line.substr(1U, line.size() - 2U));
                if (!valid_name(current_section)) {
                    return EngineResult<std::map<std::string, Properties>>::failure(
                        EngineErrorCode::InvalidArgument, "invalid Bionic linker config section name");
                }
                sections.try_emplace(current_section);
            } else {
                const std::size_t assign = line.find('=');
                if (assign == std::string::npos) {
                    return EngineResult<std::map<std::string, Properties>>::failure(
                        EngineErrorCode::InvalidArgument, "malformed Bionic linker config property");
                }
                const bool append = assign > 0U && line[assign - 1U] == '+';
                const std::size_t name_end = append ? assign - 1U : assign;
                const std::string name = trim(line.substr(0U, name_end));
                const std::string value = trim(line.substr(assign + 1U));
                if (name.empty() || name.size() > 256U ||
                    name.find_first_of(" \t\r[]") != std::string::npos) {
                    return EngineResult<std::map<std::string, Properties>>::failure(
                        EngineErrorCode::InvalidArgument, "invalid Bionic linker config property name");
                }
                ++property_count;
                if (property_count > options.maximum_properties) {
                    return EngineResult<std::map<std::string, Properties>>::failure(
                        EngineErrorCode::ResourceExhausted, "Bionic linker config exceeds property limit");
                }
                Properties& target = current_section.empty() ? global : sections[current_section];
                if (append) {
                    const auto existing = target.find(name);
                    if (existing == target.end()) {
                        target.emplace(name, value);
                    } else if (name == "additional.namespaces" ||
                               name.size() >= 6U && name.compare(name.size() - 6U, 6U, ".links") == 0) {
                        existing->second.append(",").append(value);
                    } else if (name.size() >= 6U && name.compare(name.size() - 6U, 6U, ".paths") == 0 ||
                               name.size() >= 12U && name.compare(name.size() - 12U, 12U, ".shared_libs") == 0 ||
                               name.size() >= 12U && name.compare(name.size() - 12U, 12U, ".allowed_libs") == 0 ||
                               name.size() >= 11U && name.compare(name.size() - 11U, 11U, ".whitelisted") == 0) {
                        existing->second.append(":").append(value);
                    } else {
                        return EngineResult<std::map<std::string, Properties>>::failure(
                            EngineErrorCode::InvalidArgument,
                            "Bionic += is not supported for property: " + name);
                    }
                } else {
                    target[name] = value;
                }
            }
        }
        if (newline == std::string::npos) break;
        offset = newline + 1U;
    }
    for (const auto& item : global) {
        if (item.first.rfind("dir.", 0U) != 0U) {
            return EngineResult<std::map<std::string, Properties>>::failure(
                EngineErrorCode::InvalidArgument, "unexpected global linker config property");
        }
        const std::string section = item.first.substr(4U);
        std::string directory = item.second;
        while (directory.size() > 1U && directory.back() == '/') {
            directory.pop_back();
        }
        if (!valid_name(section) || !valid_absolute_path(directory)) {
            return EngineResult<std::map<std::string, Properties>>::failure(
                EngineErrorCode::InvalidArgument, "invalid linker config executable directory mapping");
        }
        mappings[section] = std::move(directory);
    }
    return EngineResult<std::map<std::string, Properties>>::success(std::move(sections));
}

EngineResult<std::vector<std::string>> parse_list(
    const Properties& properties,
    const std::string& key,
    char delimiter,
    bool paths,
    const std::string& library_directory,
    std::uint32_t target_sdk_version = 0U,
    const std::string& vndk_version = {}) {
    const auto found = properties.find(key);
    if (found == properties.end() || found->second.empty()) {
        return EngineResult<std::vector<std::string>>::success({});
    }
    std::vector<std::string> values = split(found->second, delimiter);
    for (std::string& value : values) {
        if (value.empty()) {
            return EngineResult<std::vector<std::string>>::failure(
                EngineErrorCode::InvalidArgument, "empty item in linker config property: " + key);
        }
        if (paths) {
            std::size_t token = value.find("${LIB}");
            while (token != std::string::npos) {
                value.replace(token, 6U, library_directory);
                token = value.find("${LIB}", token + library_directory.size());
            }
            if (target_sdk_version != 0U) {
                const std::string sdk_value = std::to_string(target_sdk_version);
                std::size_t sdk_token = value.find("${SDK_VER}");
                while (sdk_token != std::string::npos) {
                    value.replace(sdk_token, 10U, sdk_value);
                    sdk_token = value.find("${SDK_VER}", sdk_token + sdk_value.size());
                }
            }
            const std::string vndk_suffix =
                vndk_version.empty() || vndk_version == "current"
                    ? std::string{}
                    : "-" + vndk_version;
            const std::string vndk_apex_suffix =
                vndk_version.empty() || vndk_version == "current"
                    ? std::string{}
                    : "v" + vndk_version;
            replace_token(value, "${VNDK_VER}", vndk_suffix);
            replace_token(value, "${VNDK_APEX_VER}", vndk_apex_suffix);
            if (!valid_absolute_path(value)) {
                return EngineResult<std::vector<std::string>>::failure(
                    EngineErrorCode::InvalidArgument, "invalid linker namespace path in: " + key);
            }
        } else if (!valid_library(value) &&
                   (key.find(".shared_libs") != std::string::npos ||
                    key.find(".allowed_libs") != std::string::npos ||
                    key.find(".whitelisted") != std::string::npos)) {
            return EngineResult<std::vector<std::string>>::failure(
                EngineErrorCode::InvalidArgument, "invalid shared library name in: " + key);
        } else if (key.find(".links") != std::string::npos && !valid_name(value)) {
            return EngineResult<std::vector<std::string>>::failure(
                EngineErrorCode::InvalidArgument, "invalid linked namespace name in: " + key);
        }
    }
    return EngineResult<std::vector<std::string>>::success(std::move(values));
}

}  // namespace

EngineResult<GuestObjectGraphOptions> make_guest_object_graph_options(
    const GuestLinkerConfig& config,
    GuestObjectGraphOptions base_options) {
    if (config.section_name.empty() || config.default_namespace.empty() ||
        config.namespaces.empty() || config.namespaces.size() > 64U) {
        return EngineResult<GuestObjectGraphOptions>::failure(
            EngineErrorCode::InvalidArgument, "invalid parsed Guest linker config model");
    }
    std::set<std::string> names;
    bool has_default = false;
    for (const GuestLinkerNamespaceConfig& name_space : config.namespaces) {
        if (!valid_name(name_space.name) || !names.insert(name_space.name).second) {
            return EngineResult<GuestObjectGraphOptions>::failure(
                EngineErrorCode::InvalidArgument, "invalid or duplicate namespace in linker config model");
        }
        has_default = has_default || name_space.name == config.default_namespace;
    }
    if (!has_default) {
        return EngineResult<GuestObjectGraphOptions>::failure(
            EngineErrorCode::InvalidArgument, "default namespace is missing from linker config model");
    }
    for (const GuestLinkerNamespaceConfig& name_space : config.namespaces) {
        for (const std::string& target : name_space.linked_namespaces) {
            if (names.find(target) == names.end() || target == name_space.name) {
                return EngineResult<GuestObjectGraphOptions>::failure(
                    EngineErrorCode::InvalidArgument, "namespace link targets missing or self namespace");
            }
            const bool allow_all = std::find(
                name_space.linked_namespaces_allow_all_shared_libraries.begin(),
                name_space.linked_namespaces_allow_all_shared_libraries.end(), target) !=
                name_space.linked_namespaces_allow_all_shared_libraries.end();
            const auto exports = name_space.linked_namespace_libraries.find(target);
            if (allow_all) {
                if (exports != name_space.linked_namespace_libraries.end()) {
                    return EngineResult<GuestObjectGraphOptions>::failure(
                        EngineErrorCode::InvalidArgument,
                        "allow_all_shared_libs cannot coexist with a shared library allowlist");
                }
            } else if (exports == name_space.linked_namespace_libraries.end() || exports->second.empty()) {
                return EngineResult<GuestObjectGraphOptions>::failure(
                    EngineErrorCode::InvalidArgument,
                    "linked namespace requires shared_libs or allow_all_shared_libs");
            }
        }
    }
    base_options.default_namespace = config.default_namespace;
    base_options.namespaces = config.namespaces;
    return EngineResult<GuestObjectGraphOptions>::success(std::move(base_options));
}

GuestLinkerConfigParser::GuestLinkerConfigParser(GuestLinkerConfigOptions options)
    : options_(std::move(options)) {}

GuestLinkerConfigParser GuestLinkerConfigParser::with_vndk_version(
    std::string version) const {
    GuestLinkerConfigOptions options = options_;
    options.vndk_version = std::move(version);
    return GuestLinkerConfigParser(std::move(options));
}

EngineResult<GuestLinkerConfig> GuestLinkerConfigParser::parse_for_executable(
    const std::string& contents,
    const std::string& executable_path,
    std::uint32_t target_sdk_version) const {
    if (!valid_absolute_path(executable_path)) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidArgument, "Guest executable path must be canonical and absolute");
    }
    std::map<std::string, std::string> mappings;
    auto sections = parse_sections(contents, mappings, options_);
    if (!sections.ok()) {
        return EngineResult<GuestLinkerConfig>::failure(
            sections.error.code, sections.error.message);
    }
    std::string selected;
    std::size_t selected_length = 0U;
    for (const auto& mapping : mappings) {
        const std::string& directory = mapping.second;
        const bool matches = executable_path == directory ||
            (executable_path.size() > directory.size() &&
             executable_path.compare(0U, directory.size(), directory) == 0 &&
             (directory == "/" || executable_path[directory.size()] == '/'));
        if (matches && directory.size() > selected_length) {
            selected = mapping.first;
            selected_length = directory.size();
        }
    }
    if (selected.empty()) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidState, "no Bionic linker config mapping matches Guest executable");
    }
    const auto section = sections.value.find(selected);
    if (section == sections.value.end()) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidArgument, "mapped Bionic linker config section is missing");
    }
    return parse_section(contents, selected, target_sdk_version);
}

EngineResult<GuestLinkerConfig> GuestLinkerConfigParser::parse_section(
    const std::string& contents,
    const std::string& section_name,
    std::uint32_t target_sdk_version) const {
    if (!valid_name(section_name)) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidArgument, "invalid Bionic linker config section name");
    }
    if (!valid_vndk_version(options_.vndk_version)) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidArgument, "invalid Guest ro.vndk.version value");
    }
    std::map<std::string, std::string> mappings;
    auto sections = parse_sections(contents, mappings, options_);
    if (!sections.ok()) {
        return EngineResult<GuestLinkerConfig>::failure(
            sections.error.code, sections.error.message);
    }
    const auto section = sections.value.find(section_name);
    if (section == sections.value.end()) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidState, "requested Bionic linker config section does not exist");
    }
    const Properties& properties = section->second;
    auto names = parse_list(properties, "additional.namespaces", ',', false, options_.library_directory);
    if (!names.ok()) {
        return EngineResult<GuestLinkerConfig>::failure(names.error.code, names.error.message);
    }
    if (names.value.size() + 1U > options_.maximum_namespaces) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::ResourceExhausted, "Bionic linker namespace count exceeds limit");
    }
    std::vector<std::string> namespace_names{"default"};
    namespace_names.insert(namespace_names.end(), names.value.begin(), names.value.end());
    std::set<std::string> unique_names;
    for (const std::string& name : namespace_names) {
        if (!valid_name(name) || !unique_names.insert(name).second) {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::InvalidArgument, "invalid or duplicate Bionic linker namespace name");
        }
    }

    GuestLinkerConfig result;
    result.section_name = section_name;
    result.default_namespace = "default";
    const auto target_sdk_opt_in = properties.find("enable.target.sdk.version");
    if (target_sdk_opt_in != properties.end()) {
        if (target_sdk_opt_in->second != "true" && target_sdk_opt_in->second != "false") {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::InvalidArgument,
                "invalid Bionic enable.target.sdk.version boolean");
        }
        result.enable_target_sdk_version = target_sdk_opt_in->second == "true";
    }
    result.target_sdk_version = target_sdk_version;
    for (const std::string& name : namespace_names) {
        GuestLinkerNamespaceConfig config;
        config.name = name;
        const std::string prefix = "namespace." + name + ".";
        const auto isolated = properties.find(prefix + "isolated");
        if (isolated != properties.end()) {
            if (isolated->second != "true" && isolated->second != "false") {
                return EngineResult<GuestLinkerConfig>::failure(
                    EngineErrorCode::InvalidArgument, "invalid Bionic namespace isolated boolean");
            }
            config.isolated = isolated->second == "true";
        }
        const auto visible = properties.find(prefix + "visible");
        if (visible != properties.end()) {
            if (visible->second != "true" && visible->second != "false") {
                return EngineResult<GuestLinkerConfig>::failure(
                    EngineErrorCode::InvalidArgument, "invalid Bionic namespace visible boolean");
            }
            config.visible = visible->second == "true";
        }
        const char* sanitizer_suffix = "";
        switch (options_.sanitizer_mode) {
            case GuestLinkerSanitizerMode::None:
                sanitizer_suffix = "";
                break;
            case GuestLinkerSanitizerMode::Address:
                sanitizer_suffix = "asan.";
                break;
            case GuestLinkerSanitizerMode::HardwareAddress:
                sanitizer_suffix = "hwasan.";
                break;
            default:
                return EngineResult<GuestLinkerConfig>::failure(
                    EngineErrorCode::InvalidArgument, "unsupported Guest linker sanitizer mode");
        }
        const std::string search_key = prefix + sanitizer_suffix + "search.paths";
        const std::string permitted_key = prefix + sanitizer_suffix + "permitted.paths";
        auto search = parse_list(properties, search_key, ':', true, options_.library_directory, target_sdk_version, options_.vndk_version);
        auto permitted = parse_list(properties, permitted_key, ':', true, options_.library_directory, target_sdk_version, options_.vndk_version);
        auto links = parse_list(properties, prefix + "links", ',', false, options_.library_directory);
        if (!search.ok() || !permitted.ok() || !links.ok()) {
            const EngineError& error = !search.ok() ? search.error : (!permitted.ok() ? permitted.error : links.error);
            return EngineResult<GuestLinkerConfig>::failure(error.code, error.message);
        }
        config.search_paths = std::move(search.value);
        config.permitted_paths = std::move(permitted.value);
        config.linked_namespaces = std::move(links.value);
        const std::string allowed_key = prefix + "allowed_libs";
        const std::string legacy_key = prefix + "whitelisted";
        const auto allowed_property = properties.find(allowed_key);
        const auto legacy_property = properties.find(legacy_key);
        if (allowed_property != properties.end() && legacy_property != properties.end()) {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::InvalidArgument,
                "Bionic namespace must not define both allowed_libs and deprecated whitelisted");
        }
        if (allowed_property != properties.end() || legacy_property != properties.end()) {
            const std::string& key = allowed_property != properties.end() ? allowed_key : legacy_key;
            auto allowed = parse_list(properties, key, ':', false, options_.library_directory);
            if (!allowed.ok()) {
                return EngineResult<GuestLinkerConfig>::failure(allowed.error.code, allowed.error.message);
            }
            config.has_allowed_libraries = true;
            config.allowed_libraries = std::move(allowed.value);
        }
        for (const std::string& target : config.linked_namespaces) {
            const std::string link_prefix = prefix + "link." + target + ".";
            const std::string link_key = link_prefix + "shared_libs";
            const std::string allow_all_key = link_prefix + "allow_all_shared_libs";
            const auto allow_all_property = properties.find(allow_all_key);
            const bool allow_all_present = allow_all_property != properties.end();
            bool allow_all = false;
            if (allow_all_present) {
                if (allow_all_property->second != "true" && allow_all_property->second != "false") {
                    return EngineResult<GuestLinkerConfig>::failure(
                        EngineErrorCode::InvalidArgument,
                        "invalid Bionic allow_all_shared_libs boolean");
                }
                allow_all = allow_all_property->second == "true";
            }
            const auto shared_property = properties.find(link_key);
            if (allow_all && shared_property != properties.end() && !shared_property->second.empty()) {
                return EngineResult<GuestLinkerConfig>::failure(
                    EngineErrorCode::InvalidArgument,
                    "Bionic namespace link cannot combine shared_libs with allow_all_shared_libs");
            }
            if (!allow_all && (shared_property == properties.end() || shared_property->second.empty())) {
                return EngineResult<GuestLinkerConfig>::failure(
                    EngineErrorCode::InvalidArgument,
                    "Bionic namespace link requires shared_libs or allow_all_shared_libs=true");
            }
            if (allow_all) {
                config.linked_namespaces_allow_all_shared_libraries.push_back(target);
            } else {
                auto libraries = parse_list(properties, link_key, ':', false, options_.library_directory);
                if (!libraries.ok()) {
                    return EngineResult<GuestLinkerConfig>::failure(
                        libraries.error.code, libraries.error.message);
                }
                config.linked_namespace_libraries.emplace(target, std::move(libraries.value));
            }
        }
        result.namespaces.push_back(std::move(config));
    }
    return EngineResult<GuestLinkerConfig>::success(std::move(result));
}

EngineResult<GuestLinkerConfig> load_guest_linker_config(
    const GuestFileReader& reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    std::size_t maximum_config_bytes,
    const std::string& config_path,
    std::uint32_t platform_api_level,
    std::size_t maximum_version_bytes) {
    if (!valid_absolute_path(config_path) || maximum_config_bytes == 0U ||
        maximum_version_bytes == 0U || !valid_absolute_path(executable_path)) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidArgument,
            "invalid Guest linker config path, executable path, or byte limit");
    }
    auto file = reader.read_file(config_path, maximum_config_bytes);
    if (!file.ok()) {
        return EngineResult<GuestLinkerConfig>::failure(
            file.error.code, file.error.message);
    }
    if (file.value.size() > maximum_config_bytes) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::ResourceExhausted,
            "Guest linker config reader exceeded requested byte limit");
    }
    const std::string contents(file.value.begin(), file.value.end());
    auto preliminary = parser.parse_for_executable(contents, executable_path);
    if (!preliminary.ok()) {
        return preliminary;
    }
    if (!preliminary.value.enable_target_sdk_version) {
        return preliminary;
    }

    const std::size_t executable_separator = executable_path.find_last_of('/');
    if (executable_separator == std::string::npos) {
        return EngineResult<GuestLinkerConfig>::failure(
            EngineErrorCode::InvalidArgument, "Guest executable has no parent directory");
    }
    const std::string executable_directory = executable_separator == 0U
        ? std::string("/")
        : executable_path.substr(0U, executable_separator);
    const std::string version_path = executable_directory == "/"
        ? std::string("/.version")
        : executable_directory + "/.version";

    std::uint32_t target_sdk_version = 0U;
    auto version_file = reader.read_file(version_path, maximum_version_bytes);
    if (!version_file.ok()) {
        if (version_file.error.code != EngineErrorCode::FileNotFound) {
            return EngineResult<GuestLinkerConfig>::failure(
                version_file.error.code,
                "failed to read Guest target SDK version file: " + version_file.error.message);
        }
        if (platform_api_level == 0U ||
            platform_api_level > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::InvalidState,
                "missing .version requires an explicit valid Guest platform API level");
        }
        target_sdk_version = platform_api_level;
    } else {
        if (version_file.value.size() > maximum_version_bytes) {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::ResourceExhausted,
                "Guest target SDK version file exceeds requested byte limit");
        }
        const std::string version_contents(version_file.value.begin(), version_file.value.end());
        const std::string normalized_version = trim(version_contents);
        if (normalized_version.empty()) {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::InvalidArgument, "Guest target SDK version file is empty");
        }
        errno = 0;
        char* parsed_end = nullptr;
        const long parsed_version = std::strtol(normalized_version.c_str(), &parsed_end, 10);
        if (errno == ERANGE || parsed_end == normalized_version.c_str() ||
            parsed_end == nullptr || *parsed_end != '\0' || parsed_version <= 0L ||
            parsed_version > static_cast<long>(std::numeric_limits<int>::max())) {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::InvalidArgument, "Guest target SDK version file is malformed");
        }
        target_sdk_version = static_cast<std::uint32_t>(parsed_version);
    }

    auto resolved = parser.parse_for_executable(
        contents, executable_path, target_sdk_version);
    if (!resolved.ok()) {
        return resolved;
    }
    resolved.value.target_sdk_version = target_sdk_version;
    return resolved;
}

EngineResult<GuestObjectGraphOptions> load_guest_object_graph_options(
    const GuestFileReader& reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    GuestObjectGraphOptions base_options,
    std::size_t maximum_config_bytes,
    const std::string& config_path,
    std::uint32_t platform_api_level,
    std::size_t maximum_version_bytes) {
    auto config = load_guest_linker_config(
        reader, executable_path, parser, maximum_config_bytes, config_path,
        platform_api_level, maximum_version_bytes);
    if (!config.ok()) {
        return EngineResult<GuestObjectGraphOptions>::failure(
            config.error.code, config.error.message);
    }
    return make_guest_object_graph_options(config.value, std::move(base_options));
}


EngineResult<GuestLinkerConfig> load_guest_linker_config(
    const GuestFileReader& reader,
    const GuestPropertyReader& property_reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    std::size_t maximum_config_bytes,
    const std::string& config_path,
    std::uint32_t platform_api_level,
    std::size_t maximum_version_bytes) {
    constexpr std::size_t kMaximumVndkVersionBytes = 16U;
    auto property = property_reader.read_property(
        "ro.vndk.version", kMaximumVndkVersionBytes);
    std::string vndk_version;
    if (property.ok()) {
        if (property.value.size() > kMaximumVndkVersionBytes) {
            return EngineResult<GuestLinkerConfig>::failure(
                EngineErrorCode::ResourceExhausted,
                "Guest ro.vndk.version property exceeds byte limit");
        }
        vndk_version = std::move(property.value);
    } else if (property.error.code != EngineErrorCode::FileNotFound) {
        return EngineResult<GuestLinkerConfig>::failure(
            property.error.code,
            "failed to read Guest ro.vndk.version property: " + property.error.message);
    }

    const GuestLinkerConfigParser guest_parser =
        parser.with_vndk_version(std::move(vndk_version));
    return load_guest_linker_config(
        reader, executable_path, guest_parser, maximum_config_bytes,
        config_path, platform_api_level, maximum_version_bytes);
}

EngineResult<GuestObjectGraphOptions> load_guest_object_graph_options(
    const GuestFileReader& reader,
    const GuestPropertyReader& property_reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    GuestObjectGraphOptions base_options,
    std::size_t maximum_config_bytes,
    const std::string& config_path,
    std::uint32_t platform_api_level,
    std::size_t maximum_version_bytes) {
    auto config = load_guest_linker_config(
        reader, property_reader, executable_path, parser,
        maximum_config_bytes, config_path, platform_api_level,
        maximum_version_bytes);
    if (!config.ok()) {
        return EngineResult<GuestObjectGraphOptions>::failure(
            config.error.code, config.error.message);
    }
    return make_guest_object_graph_options(config.value, std::move(base_options));
}

}  // namespace zerodroid::userspace
