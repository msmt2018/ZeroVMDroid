#include "zerodroid/userspace_engine/guest_object_graph.h"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace zerodroid::userspace {
namespace {

bool valid_absolute_path(const std::string& path) {
    if (path.empty() || path.front() != '/' || path.size() > 4096U ||
        path.find('\0') != std::string::npos) {
        return false;
    }
    if (path == "/") {
        return true;
    }
    std::size_t begin = 1U;
    while (begin < path.size()) {
        const std::size_t separator = path.find('/', begin);
        const std::size_t end = separator == std::string::npos ? path.size() : separator;
        if (end == begin) {
            return false;
        }
        const std::string component = path.substr(begin, end - begin);
        if (component == "." || component == "..") {
            return false;
        }
        if (separator == std::string::npos) {
            return true;
        }
        begin = separator + 1U;
        if (begin == path.size()) {
            return false;
        }
    }
    return false;
}

bool valid_namespace_name(const std::string& name) {
    if (name.empty() || name.size() > 128U || name.find('\0') != std::string::npos) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](unsigned char value) {
        return (value >= 'a' && value <= 'z') ||
            (value >= 'A' && value <= 'Z') ||
            (value >= '0' && value <= '9') || value == '_' || value == '-' || value == '.';
    });
}

bool valid_dependency_name(const std::string& name) {
    return !name.empty() && name.size() <= 255U &&
        name != "." && name != ".." &&
        name.find('/') == std::string::npos &&
        name.find('\0') == std::string::npos;
}

EngineResult<std::string> join_library_path(
    const std::string& directory,
    const std::string& name) {
    if (!valid_absolute_path(directory) || !valid_dependency_name(name)) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument, "invalid Guest library search path or dependency name");
    }
    std::string path = directory;
    while (path.size() > 1U && path.back() == '/') {
        path.pop_back();
    }
    path.push_back('/');
    path.append(name);
    if (path.size() > 4096U) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument, "resolved Guest library path exceeds limit");
    }
    return EngineResult<std::string>::success(std::move(path));
}


EngineResult<std::string> normalize_absolute_directory(const std::string& path) {
    if (path.empty() || path.front() != '/' || path.size() > 4096U ||
        path.find('\0') != std::string::npos) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument, "dynamic library path must be absolute");
    }
    std::vector<std::string> components;
    std::size_t begin = 1U;
    while (begin <= path.size()) {
        const std::size_t separator = path.find('/', begin);
        const std::size_t end = separator == std::string::npos ? path.size() : separator;
        const std::string component = path.substr(begin, end - begin);
        if (!component.empty() && component != ".") {
            if (component == "..") {
                if (components.empty()) {
                    return EngineResult<std::string>::failure(
                        EngineErrorCode::InvalidArgument, "dynamic library path escapes Guest root");
                }
                components.pop_back();
            } else {
                components.push_back(component);
            }
        }
        if (separator == std::string::npos) break;
        begin = separator + 1U;
    }
    std::string normalized = "/";
    for (std::size_t index = 0U; index < components.size(); ++index) {
        if (index != 0U) normalized.push_back('/');
        normalized.append(components[index]);
    }
    return EngineResult<std::string>::success(std::move(normalized));
}

bool path_is_within_root(const std::string& path, const std::string& root) {
    if (path == root) return true;
    if (root == "/") return !path.empty() && path.front() == '/';
    return path.size() > root.size() &&
        path.compare(0U, root.size(), root) == 0 && path[root.size()] == '/';
}

bool namespace_allows_dynamic_directory(
    const std::string& directory,
    const GuestLinkerNamespaceConfig& name_space) {
    const std::vector<std::string>& roots = name_space.permitted_paths.empty()
        ? name_space.search_paths
        : name_space.permitted_paths;
    return std::any_of(roots.begin(), roots.end(),
        [&directory](const std::string& root) {
            return path_is_within_root(directory, root);
        });
}

bool namespace_allows_directory(
    const std::string& directory,
    const GuestLinkerNamespaceConfig& name_space) {
    if (!name_space.isolated) return true;

    for (const std::string& search_path : name_space.search_paths) {
        std::string normalized_search_path = search_path;
        while (normalized_search_path.size() > 1U &&
               normalized_search_path.back() == '/') {
            normalized_search_path.pop_back();
        }
        if (directory == normalized_search_path) return true;
    }
    return std::any_of(
        name_space.permitted_paths.begin(),
        name_space.permitted_paths.end(),
        [&directory](const std::string& permitted_root) {
            return path_is_within_root(directory, permitted_root);
        });
}

EngineResult<std::vector<std::string>> expand_dynamic_path(
    const std::string& value,
    const std::string& object_path,
    const GuestLinkerNamespaceConfig& name_space) {
    std::vector<std::string> result;
    if (value.empty()) return EngineResult<std::vector<std::string>>::success(std::move(result));
    const std::size_t slash = object_path.find_last_of('/');
    const std::string origin = object_path.substr(0U, slash == 0U ? 1U : slash);
    std::size_t begin = 0U;
    while (begin <= value.size()) {
        const std::size_t separator = value.find(':', begin);
        const std::size_t end = separator == std::string::npos ? value.size() : separator;
        std::string entry = value.substr(begin, end - begin);
        if (entry.empty()) {
            return EngineResult<std::vector<std::string>>::failure(
                EngineErrorCode::InvalidArgument, "empty RPATH/RUNPATH component is not permitted");
        }
        std::size_t token = entry.find("$");
        while (token != std::string::npos) {
            const bool origin_token =
                entry.compare(token, 7U, "$ORIGIN") == 0 &&
                (token + 7U == entry.size() || entry[token + 7U] == '/');
            const bool braced_origin_token =
                entry.compare(token, 9U, "\${ORIGIN}") == 0 &&
                (token + 9U == entry.size() || entry[token + 9U] == '/');
            if (origin_token) {
                entry.replace(token, 7U, origin);
            } else if (braced_origin_token) {
                entry.replace(token, 9U, origin);
            } else {
                return EngineResult<std::vector<std::string>>::failure(
                    EngineErrorCode::InvalidArgument, "unsupported RPATH/RUNPATH token");
            }
            token = entry.find("$", token + origin.size());
        }
        auto normalized = normalize_absolute_directory(entry);
        if (!normalized.ok()) {
            return EngineResult<std::vector<std::string>>::failure(
                normalized.error.code, normalized.error.message);
        }
        const std::vector<std::string>& permitted_roots =
            name_space.permitted_paths.empty()
                ? name_space.search_paths
                : name_space.permitted_paths;
        const bool permitted = std::any_of(
            permitted_roots.begin(), permitted_roots.end(),
            [&normalized](const std::string& root) {
                return path_is_within_root(normalized.value, root);
            });
        if (!permitted) {
            return EngineResult<std::vector<std::string>>::failure(
                EngineErrorCode::InvalidArgument,
                "expanded RPATH/RUNPATH directory is outside namespace permitted paths");
        }
        if (std::find(result.begin(), result.end(), normalized.value) == result.end()) {
            result.push_back(std::move(normalized.value));
        }
        if (separator == std::string::npos) break;
        begin = separator + 1U;
    }
    return EngineResult<std::vector<std::string>>::success(std::move(result));
}

class GraphBuild final {
public:
    GraphBuild(
        const GuestObjectGraphOptions& options,
        const GuestElfLoader& elf_loader,
        const GuestLinker& linker,
        const GuestAddressSpace& address_space,
        const GuestFileReader& file_reader)
        : options_(options),
          elf_loader_(elf_loader),
          linker_(linker),
          address_space_(address_space),
          file_reader_(file_reader) {}

    EngineResult<GuestObjectGraph> run(
        const std::string& root_path,
        const std::vector<std::uint8_t>& root_image) {
        if (options_.maximum_objects == 0U ||
            options_.maximum_dependency_depth == 0U ||
            options_.maximum_object_bytes == 0U ||
            options_.maximum_total_file_bytes == 0U ||
            !valid_namespace_name(options_.default_namespace)) {
            return EngineResult<GuestObjectGraph>::failure(
                EngineErrorCode::InvalidArgument, "Guest object graph limits or default namespace are invalid");
        }
        if (!valid_absolute_path(root_path)) {
            return EngineResult<GuestObjectGraph>::failure(
                EngineErrorCode::InvalidArgument, "Guest root object path must be absolute and traversal-free");
        }
        auto namespace_result = initialize_namespaces();
        if (!namespace_result.ok()) {
            return EngineResult<GuestObjectGraph>::failure(
                namespace_result.code, namespace_result.message);
        }
        if (find_namespace(options_.default_namespace) == nullptr) {
            return EngineResult<GuestObjectGraph>::failure(
                EngineErrorCode::InvalidArgument, "default Guest linker namespace is not configured");
        }

        auto root = add_object(root_path, root_image, 0U, options_.default_namespace, {});
        if (!root.ok()) {
            return EngineResult<GuestObjectGraph>::failure(root.error.code, root.error.message);
        }
        graph_.root_index = root.value;
        build_symbol_scopes();
        return EngineResult<GuestObjectGraph>::success(std::move(graph_));
    }

private:
    struct DependencyFile final {
        std::string path;
        std::vector<std::uint8_t> bytes;
        std::string namespace_name;
    };

    const GuestObjectGraphOptions& options_;
    const GuestElfLoader& elf_loader_;
    const GuestLinker& linker_;
    const GuestAddressSpace& address_space_;
    const GuestFileReader& file_reader_;
    GuestObjectGraph graph_;
    std::vector<GuestLinkerNamespaceConfig> namespace_configs_;
    std::map<std::pair<std::string, std::string>, std::size_t> object_indices_;
    std::map<std::pair<std::string, std::string>, std::size_t> soname_indices_;

    const GuestLinkerNamespaceConfig* find_namespace(const std::string& name) const {
        const auto found = std::find_if(
            namespace_configs_.begin(), namespace_configs_.end(),
            [&name](const GuestLinkerNamespaceConfig& item) { return item.name == name; });
        return found == namespace_configs_.end() ? nullptr : &*found;
    }

    bool namespace_exports_library(
        const GuestLinkerNamespaceConfig& requester,
        const std::string& target_namespace,
        const std::string& library_name) const {
        if (std::find(requester.linked_namespaces.begin(),
                      requester.linked_namespaces.end(), target_namespace) ==
            requester.linked_namespaces.end()) return false;
        if (std::find(requester.linked_namespaces_allow_all_shared_libraries.begin(),
                      requester.linked_namespaces_allow_all_shared_libraries.end(), target_namespace) !=
            requester.linked_namespaces_allow_all_shared_libraries.end()) {
            return true;
        }
        const auto policy = requester.linked_namespace_libraries.find(target_namespace);
        return policy != requester.linked_namespace_libraries.end() &&
            std::find(policy->second.begin(), policy->second.end(), library_name) !=
                policy->second.end();
    }

    EngineError initialize_namespaces() {
        namespace_configs_ = options_.namespaces;
        if (namespace_configs_.empty()) {
            namespace_configs_.push_back(GuestLinkerNamespaceConfig{
                options_.default_namespace, options_.library_search_paths, {}
            });
        }
        if (namespace_configs_.size() > 64U) {
            return {EngineErrorCode::ResourceExhausted, "Guest linker namespace count exceeds limit"};
        }
        std::set<std::string> names;
        for (const GuestLinkerNamespaceConfig& item : namespace_configs_) {
            if (!valid_namespace_name(item.name) ||
                !names.insert(item.name).second) {
                return {EngineErrorCode::InvalidArgument,
                        "Guest linker namespace names must be unique"};
            }
            if (item.search_paths.size() > 256U || item.linked_namespaces.size() > 64U ||
                item.linked_namespace_libraries.size() > 64U ||
                item.linked_namespaces_allow_all_shared_libraries.size() > 64U ||
                item.permitted_paths.size() > 256U || item.allowed_libraries.size() > 1024U) {
                return {EngineErrorCode::ResourceExhausted,
                        "Guest linker namespace path or link count exceeds limit"};
            }
            for (const std::string& path : item.search_paths) {
                if (!valid_absolute_path(path)) {
                    return {EngineErrorCode::InvalidArgument,
                            "Guest linker namespace search paths must be absolute and traversal-free"};
                }
            }
            for (const std::string& path : item.permitted_paths) {
                if (!valid_absolute_path(path)) {
                    return {EngineErrorCode::InvalidArgument,
                            "Guest linker namespace permitted paths must be absolute and traversal-free"};
                }
            }
            std::set<std::string> allowed_libraries;
            for (const std::string& library : item.allowed_libraries) {
                if (!valid_dependency_name(library) || !allowed_libraries.insert(library).second) {
                    return {EngineErrorCode::InvalidArgument,
                            "Guest linker namespace allowed library names must be valid and unique"};
                }
            }
            if (!item.has_allowed_libraries && !item.allowed_libraries.empty()) {
                return {EngineErrorCode::InvalidArgument,
                        "namespace allowed library values require an explicit allowlist property"};
            }
        }
        for (const GuestLinkerNamespaceConfig& item : namespace_configs_) {
            std::set<std::string> unrestricted_links;
            for (const std::string& target : item.linked_namespaces_allow_all_shared_libraries) {
                if (std::find(item.linked_namespaces.begin(), item.linked_namespaces.end(), target) ==
                        item.linked_namespaces.end() ||
                    find_namespace(target) == nullptr || !unrestricted_links.insert(target).second ||
                    item.linked_namespace_libraries.find(target) != item.linked_namespace_libraries.end()) {
                    return {EngineErrorCode::InvalidArgument,
                            "allow_all_shared_libs must target one unique linked namespace without shared_libs"};
                }
            }
            std::set<std::string> links;
            for (const std::string& linked : item.linked_namespaces) {
                if (find_namespace(linked) == nullptr || linked == item.name ||
                    !links.insert(linked).second) {
                    return {EngineErrorCode::InvalidArgument,
                            "Guest linker namespace link references an unknown, self or duplicate namespace"};
                }
            }
        }
        for (const GuestLinkerNamespaceConfig& item : namespace_configs_) {
            for (const auto& policy : item.linked_namespace_libraries) {
                if (std::find(item.linked_namespaces.begin(), item.linked_namespaces.end(),
                              policy.first) == item.linked_namespaces.end() ||
                    find_namespace(policy.first) == nullptr || policy.second.size() > 1024U) {
                    return {EngineErrorCode::InvalidArgument,
                            "namespace export policy must target a linked namespace and stay bounded"};
                }
                std::set<std::string> unique_libraries;
                for (const std::string& library : policy.second) {
                    if (!valid_dependency_name(library) || !unique_libraries.insert(library).second) {
                        return {EngineErrorCode::InvalidArgument,
                                "namespace exported library names must be valid and unique"};
                    }
                }
            }
        }
        graph_.namespaces = namespace_configs_;
        return EngineError::success();
    }

    std::optional<std::size_t> find_visible_soname(
        const std::string& soname,
        const std::string& requester_namespace) const {
        const GuestLinkerNamespaceConfig* requester = find_namespace(requester_namespace);
        if (requester == nullptr) {
            return std::nullopt;
        }
        const auto own = soname_indices_.find({requester_namespace, soname});
        if (own != soname_indices_.end() && namespace_allows_library(*requester, soname)) {
            return own->second;
        }
        for (const std::string& linked_name : requester->linked_namespaces) {
            if (!namespace_exports_library(*requester, linked_name, soname)) continue;
            const GuestLinkerNamespaceConfig* linked_namespace = find_namespace(linked_name);
            if (linked_namespace == nullptr || !namespace_allows_library(*linked_namespace, soname)) continue;
            const auto linked = soname_indices_.find({linked_name, soname});
            if (linked != soname_indices_.end()) return linked->second;
        }
        return std::nullopt;
    }

    bool namespace_allows_library(const GuestLinkerNamespaceConfig& name_space,
                                  const std::string& library_name) const {
        return !name_space.has_allowed_libraries ||
            std::find(name_space.allowed_libraries.begin(), name_space.allowed_libraries.end(), library_name) !=
                name_space.allowed_libraries.end();
    }

    EngineResult<DependencyFile> read_from_namespace(
        const std::string& dependency,
        const GuestLinkerNamespaceConfig& target_namespace,
        const std::vector<std::string>& dynamic_directories = {}) const {
        if (!namespace_allows_library(target_namespace, dependency)) {
            return EngineResult<DependencyFile>::failure(
                EngineErrorCode::InvalidState,
                "library is excluded by namespace allowed_libs policy: " + dependency);
        }
        std::vector<std::string> directories = dynamic_directories;
        for (const std::string& directory : target_namespace.search_paths) {
            if (std::find(directories.begin(), directories.end(), directory) == directories.end()) {
                directories.push_back(directory);
            }
        }
        for (std::size_t index = 0U; index < directories.size(); ++index) {
            const std::string& directory = directories[index];
            if (index < dynamic_directories.size() &&
                !namespace_allows_dynamic_directory(directory, target_namespace)) {
                continue;
            }
            if (!namespace_allows_directory(directory, target_namespace)) {
                continue;
            }
            auto candidate = join_library_path(directory, dependency);
            if (!candidate.ok()) {
                return EngineResult<DependencyFile>::failure(
                    candidate.error.code, candidate.error.message);
            }
            auto bytes = file_reader_.read_file(candidate.value, options_.maximum_object_bytes);
            if (bytes.ok()) {
                if (bytes.value.empty() || bytes.value.size() > options_.maximum_object_bytes) {
                    return EngineResult<DependencyFile>::failure(
                        EngineErrorCode::ResourceExhausted,
                        "Guest dependency is empty or exceeds per-object byte limit");
                }
                return EngineResult<DependencyFile>::success(DependencyFile{
                    std::move(candidate.value), std::move(bytes.value), target_namespace.name
                });
            }
        }
        return EngineResult<DependencyFile>::failure(
            EngineErrorCode::InvalidState,
            "Guest dependency was not found in namespace " + target_namespace.name);
    }

    EngineResult<DependencyFile> read_dependency(
        const std::string& name,
        const std::string& requester_namespace,
        const std::vector<std::string>& dynamic_directories) const {
        if (!valid_dependency_name(name)) {
            return EngineResult<DependencyFile>::failure(
                EngineErrorCode::InvalidArgument,
                "DT_NEEDED entry must be a plain library filename");
        }
        const GuestLinkerNamespaceConfig* requester = find_namespace(requester_namespace);
        if (requester == nullptr) {
            return EngineResult<DependencyFile>::failure(
                EngineErrorCode::InvalidState, "requesting Guest linker namespace is missing");
        }
        auto own = read_from_namespace(name, *requester, dynamic_directories);
        if (own.ok()) {
            return own;
        }
        for (const std::string& linked_name : requester->linked_namespaces) {
            if (!namespace_exports_library(*requester, linked_name, name)) continue;
            const GuestLinkerNamespaceConfig* linked = find_namespace(linked_name);
            if (linked == nullptr) {
                return EngineResult<DependencyFile>::failure(
                    EngineErrorCode::InvalidState, "linked Guest linker namespace disappeared");
            }
            auto candidate = read_from_namespace(name, *linked);
            if (candidate.ok()) {
                return candidate;
            }
        }
        return EngineResult<DependencyFile>::failure(
            EngineErrorCode::InvalidState,
            "DT_NEEDED dependency " + name + " is not visible from namespace " + requester_namespace);
    }

    EngineResult<std::size_t> add_object(
        const std::string& path,
        const std::vector<std::uint8_t>& bytes,
        std::size_t depth,
        const std::string& namespace_name,
        const std::vector<std::string>& inherited_rpath) {
        const auto key = std::make_pair(namespace_name, path);
        const auto existing = object_indices_.find(key);
        if (existing != object_indices_.end()) {
            return EngineResult<std::size_t>::success(existing->second);
        }
        if (depth > options_.maximum_dependency_depth) {
            return EngineResult<std::size_t>::failure(
                EngineErrorCode::ResourceExhausted, "Guest dependency depth limit exceeded");
        }
        if (bytes.empty() || bytes.size() > options_.maximum_object_bytes ||
            graph_.objects.size() >= options_.maximum_objects ||
            graph_.total_file_bytes > options_.maximum_total_file_bytes ||
            bytes.size() > options_.maximum_total_file_bytes - graph_.total_file_bytes) {
            return EngineResult<std::size_t>::failure(
                EngineErrorCode::ResourceExhausted, "Guest object graph resource limit exceeded");
        }

        auto loaded = elf_loader_.load(bytes, address_space_);
        if (!loaded.ok()) {
            return EngineResult<std::size_t>::failure(loaded.error.code, path + ": " + loaded.error.message);
        }
        auto dynamic = linker_.inspect(loaded.value);
        if (!dynamic.ok()) {
            return EngineResult<std::size_t>::failure(dynamic.error.code, path + ": " + dynamic.error.message);
        }

        const std::size_t index = graph_.objects.size();
        object_indices_.emplace(key, index);
        graph_.objects.push_back(GuestLoadedObject{
            path, std::move(loaded.value), std::move(dynamic.value), {}, namespace_name, {}, {}
        });
        const std::size_t file_name_separator = path.find_last_of('/');
        const std::string file_name = path.substr(
            file_name_separator == std::string::npos ? 0U : file_name_separator + 1U);
        if (!file_name.empty()) graph_.objects[index].namespace_visible_names.push_back(file_name);
        const std::string& soname = graph_.objects[index].dynamic_info.soname;
        if (!soname.empty() && soname != file_name) {
            graph_.objects[index].namespace_visible_names.push_back(soname);
        }
        if (!soname.empty()) {
            const auto inserted = soname_indices_.emplace(
                std::make_pair(namespace_name, soname), index);
            if (!inserted.second && inserted.first->second != index) {
                return EngineResult<std::size_t>::failure(
                    EngineErrorCode::InvalidArgument,
                    "duplicate Guest ELF SONAME in namespace " + namespace_name + ": " + soname);
            }
        }
        graph_.total_file_bytes += bytes.size();

        const GuestElfDynamicInfo& dynamic_info = graph_.objects[index].dynamic_info;
        const GuestLinkerNamespaceConfig* current_namespace = find_namespace(namespace_name);
        if (current_namespace == nullptr) {
            return EngineResult<std::size_t>::failure(
                EngineErrorCode::InvalidState, "loaded object namespace disappeared");
        }
        std::vector<std::string> own_rpath;
        if (!dynamic_info.runpath.empty()) {
            auto expanded = expand_dynamic_path(dynamic_info.runpath, path, *current_namespace);
            if (!expanded.ok()) return EngineResult<std::size_t>::failure(
                expanded.error.code, path + ": " + expanded.error.message);
            own_rpath = std::move(expanded.value);
        } else if (!dynamic_info.rpath.empty()) {
            auto expanded = expand_dynamic_path(dynamic_info.rpath, path, *current_namespace);
            if (!expanded.ok()) return EngineResult<std::size_t>::failure(
                expanded.error.code, path + ": " + expanded.error.message);
            own_rpath = std::move(expanded.value);
        }
        std::vector<std::string> dynamic_directories = own_rpath;
        if (dynamic_info.runpath.empty()) {
            for (const std::string& inherited : inherited_rpath) {
                if (std::find(dynamic_directories.begin(), dynamic_directories.end(), inherited) ==
                    dynamic_directories.end()) dynamic_directories.push_back(inherited);
            }
        }
        std::vector<std::string> child_inherited_rpath = inherited_rpath;
        if (dynamic_info.runpath.empty()) {
            for (const std::string& own : own_rpath) {
                if (std::find(child_inherited_rpath.begin(), child_inherited_rpath.end(), own) ==
                    child_inherited_rpath.end()) child_inherited_rpath.push_back(own);
            }
        }
        const std::vector<GuestElfDependency> dependencies = dynamic_info.dependencies;
        for (const GuestElfDependency& dependency : dependencies) {
            const auto soname_target = find_visible_soname(dependency.name, namespace_name);
            if (soname_target.has_value()) {
                graph_.objects[index].dependencies.push_back(*soname_target);
                auto& visible_names = graph_.objects[*soname_target].namespace_visible_names;
                if (std::find(visible_names.begin(), visible_names.end(), dependency.name) ==
                    visible_names.end()) visible_names.push_back(dependency.name);
                continue;
            }
            auto dependency_file = read_dependency(
                dependency.name, namespace_name, dynamic_directories);
            if (!dependency_file.ok()) {
                return EngineResult<std::size_t>::failure(
                    dependency_file.error.code, dependency_file.error.message);
            }
            const std::vector<std::string> child_namespace_inherited_rpath =
                dependency_file.value.namespace_name == namespace_name
                    ? child_inherited_rpath
                    : std::vector<std::string>{};
            auto child = add_object(
                dependency_file.value.path,
                dependency_file.value.bytes,
                depth + 1U,
                dependency_file.value.namespace_name,
                child_namespace_inherited_rpath);
            if (!child.ok()) {
                return child;
            }
            graph_.objects[index].dependencies.push_back(child.value);
            auto& visible_names = graph_.objects[child.value].namespace_visible_names;
            if (std::find(visible_names.begin(), visible_names.end(), dependency.name) ==
                visible_names.end()) visible_names.push_back(dependency.name);
        }
        return EngineResult<std::size_t>::success(index);
    }

    void build_symbol_scopes() {
        for (std::size_t requester_index = 0U;
             requester_index < graph_.objects.size(); ++requester_index) {
            GuestLoadedObject& requester = graph_.objects[requester_index];
            const GuestLinkerNamespaceConfig* config = find_namespace(requester.namespace_name);
            std::vector<std::size_t> scope;
            scope.reserve(graph_.objects.size());
            if (requester_index != graph_.root_index) {
                scope.push_back(graph_.root_index);
            }
            for (std::size_t candidate = 0U; candidate < graph_.objects.size(); ++candidate) {
                if (candidate == graph_.root_index || candidate == requester_index) {
                    continue;
                }
                const GuestLoadedObject& candidate_object = graph_.objects[candidate];
                if (candidate_object.namespace_name == requester.namespace_name) {
                    scope.push_back(candidate);
                    continue;
                }
                if (config == nullptr) continue;
                const bool exported = std::any_of(
                    candidate_object.namespace_visible_names.begin(),
                    candidate_object.namespace_visible_names.end(),
                    [&](const std::string& library) {
                        return namespace_exports_library(
                            *config, candidate_object.namespace_name, library);
                    });
                if (exported) scope.push_back(candidate);
            }
            if (requester_index == graph_.root_index) {
                scope.insert(scope.begin(), graph_.root_index);
            } else {
                scope.push_back(requester_index);
            }
            requester.visible_object_indices = std::move(scope);
        }
    }
};

}  // namespace

GuestObjectGraphLoader::GuestObjectGraphLoader(
    GuestObjectGraphOptions options,
    GuestElfLoadOptions elf_options,
    GuestLinkerOptions linker_options)
    : options_(std::move(options)),
      elf_loader_(std::move(elf_options)),
      linker_(std::move(linker_options)) {}

EngineResult<GuestObjectGraph> GuestObjectGraphLoader::load(
    const std::string& root_path,
    const std::vector<std::uint8_t>& root_image,
    const GuestAddressSpace& address_space,
    const GuestFileReader& file_reader) const {
    GraphBuild build(
        options_, elf_loader_, linker_, address_space, file_reader);
    return build.run(root_path, root_image);
}

}  // namespace zerodroid::userspace
