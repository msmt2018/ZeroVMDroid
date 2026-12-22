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
    std::size_t begin = 1U;
    while (begin <= path.size()) {
        const std::size_t separator = path.find('/', begin);
        const std::size_t end = separator == std::string::npos ? path.size() : separator;
        const std::string component = path.substr(begin, end - begin);
        if (component == "." || component == "..") {
            return false;
        }
        if (separator == std::string::npos) {
            break;
        }
        begin = separator + 1U;
    }
    return true;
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

        auto root = add_object(root_path, root_image, 0U, options_.default_namespace);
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
            if (!valid_namespace_name(item.name) || item.search_paths.empty() ||
                !names.insert(item.name).second) {
                return {EngineErrorCode::InvalidArgument,
                        "Guest linker namespace names must be unique and search paths non-empty"};
            }
            if (item.search_paths.size() > 256U || item.linked_namespaces.size() > 64U) {
                return {EngineErrorCode::ResourceExhausted,
                        "Guest linker namespace path or link count exceeds limit"};
            }
            for (const std::string& path : item.search_paths) {
                if (!valid_absolute_path(path)) {
                    return {EngineErrorCode::InvalidArgument,
                            "Guest linker namespace search paths must be absolute and traversal-free"};
                }
            }
        }
        for (const GuestLinkerNamespaceConfig& item : namespace_configs_) {
            std::set<std::string> links;
            for (const std::string& linked : item.linked_namespaces) {
                if (find_namespace(linked) == nullptr || linked == item.name ||
                    !links.insert(linked).second) {
                    return {EngineErrorCode::InvalidArgument,
                            "Guest linker namespace link references an unknown, self or duplicate namespace"};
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
        if (own != soname_indices_.end()) {
            return own->second;
        }
        for (const std::string& linked_name : requester->linked_namespaces) {
            const auto linked = soname_indices_.find({linked_name, soname});
            if (linked != soname_indices_.end()) {
                return linked->second;
            }
        }
        return std::nullopt;
    }

    EngineResult<DependencyFile> read_from_namespace(
        const std::string& dependency,
        const GuestLinkerNamespaceConfig& target_namespace) const {
        for (const std::string& directory : target_namespace.search_paths) {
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
        const std::string& requester_namespace) const {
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
        auto own = read_from_namespace(name, *requester);
        if (own.ok()) {
            return own;
        }
        for (const std::string& linked_name : requester->linked_namespaces) {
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
        const std::string& namespace_name) {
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
            path, std::move(loaded.value), std::move(dynamic.value), {}, namespace_name, {}
        });
        const std::string& soname = graph_.objects[index].dynamic_info.soname;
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

        const std::vector<GuestElfDependency> dependencies =
            graph_.objects[index].dynamic_info.dependencies;
        for (const GuestElfDependency& dependency : dependencies) {
            const auto soname_target = find_visible_soname(dependency.name, namespace_name);
            if (soname_target.has_value()) {
                graph_.objects[index].dependencies.push_back(*soname_target);
                continue;
            }
            auto dependency_file = read_dependency(dependency.name, namespace_name);
            if (!dependency_file.ok()) {
                return EngineResult<std::size_t>::failure(
                    dependency_file.error.code, dependency_file.error.message);
            }
            auto child = add_object(
                dependency_file.value.path,
                dependency_file.value.bytes,
                depth + 1U,
                dependency_file.value.namespace_name);
            if (!child.ok()) {
                return child;
            }
            graph_.objects[index].dependencies.push_back(child.value);
        }
        return EngineResult<std::size_t>::success(index);
    }

    void build_symbol_scopes() {
        for (std::size_t requester_index = 0U;
             requester_index < graph_.objects.size(); ++requester_index) {
            GuestLoadedObject& requester = graph_.objects[requester_index];
            std::set<std::string> visible_namespaces;
            visible_namespaces.insert(requester.namespace_name);
            const GuestLinkerNamespaceConfig* config = find_namespace(requester.namespace_name);
            if (config != nullptr) {
                visible_namespaces.insert(
                    config->linked_namespaces.begin(), config->linked_namespaces.end());
            }
            std::vector<std::size_t> scope;
            scope.reserve(graph_.objects.size());
            if (requester_index != graph_.root_index) {
                scope.push_back(graph_.root_index);
            }
            for (std::size_t candidate = 0U; candidate < graph_.objects.size(); ++candidate) {
                if (candidate == graph_.root_index || candidate == requester_index) {
                    continue;
                }
                if (visible_namespaces.find(graph_.objects[candidate].namespace_name) !=
                    visible_namespaces.end()) {
                    scope.push_back(candidate);
                }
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
