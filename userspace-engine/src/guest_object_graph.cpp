#include "zerodroid/userspace_engine/guest_object_graph.h"

#include <limits>
#include <map>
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
            options_.library_search_paths.empty()) {
            return EngineResult<GuestObjectGraph>::failure(
                EngineErrorCode::InvalidArgument, "Guest object graph limits and search paths must be non-empty");
        }
        if (!valid_absolute_path(root_path)) {
            return EngineResult<GuestObjectGraph>::failure(
                EngineErrorCode::InvalidArgument, "Guest root object path must be absolute and traversal-free");
        }
        auto root = add_object(root_path, root_image, 0U);
        if (!root.ok()) {
            return EngineResult<GuestObjectGraph>::failure(root.error.code, root.error.message);
        }
        graph_.root_index = root.value;
        return EngineResult<GuestObjectGraph>::success(std::move(graph_));
    }

private:
    const GuestObjectGraphOptions& options_;
    const GuestElfLoader& elf_loader_;
    const GuestLinker& linker_;
    const GuestAddressSpace& address_space_;
    const GuestFileReader& file_reader_;
    GuestObjectGraph graph_;
    std::map<std::string, std::size_t> object_indices_;

    EngineResult<std::vector<std::uint8_t>> read_dependency(const std::string& name) const {
        if (!valid_dependency_name(name)) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::InvalidArgument,
                "DT_NEEDED entry must be a plain library filename");
        }
        EngineError last_error{
            EngineErrorCode::InvalidState,
            "Guest dependency was not found in configured library search paths"
        };
        for (const std::string& directory : options_.library_search_paths) {
            auto candidate = join_library_path(directory, name);
            if (!candidate.ok()) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    candidate.error.code, candidate.error.message);
            }
            auto bytes = file_reader_.read_file(candidate.value, options_.maximum_object_bytes);
            if (bytes.ok()) {
                if (bytes.value.empty() || bytes.value.size() > options_.maximum_object_bytes) {
                    return EngineResult<std::vector<std::uint8_t>>::failure(
                        EngineErrorCode::ResourceExhausted,
                        "Guest dependency is empty or exceeds per-object byte limit");
                }
                return bytes;
            }
            last_error = bytes.error;
        }
        return EngineResult<std::vector<std::uint8_t>>::failure(
            last_error.code, "unable to read DT_NEEDED dependency " + name +
                ": " + last_error.message);
    }

    EngineResult<std::size_t> add_object(
        const std::string& path,
        const std::vector<std::uint8_t>& bytes,
        std::size_t depth) {
        const auto existing = object_indices_.find(path);
        if (existing != object_indices_.end()) {
            return EngineResult<std::size_t>::success(existing->second);
        }
        if (depth > options_.maximum_dependency_depth) {
            return EngineResult<std::size_t>::failure(
                EngineErrorCode::ResourceExhausted, "Guest dependency depth limit exceeded");
        }
        if (bytes.empty() || bytes.size() > options_.maximum_object_bytes ||
            graph_.objects.size() >= options_.maximum_objects ||
            bytes.size() > options_.maximum_total_file_bytes -
                graph_.total_file_bytes) {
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
        object_indices_.emplace(path, index);
        graph_.objects.push_back(GuestLoadedObject{
            path, std::move(loaded.value), std::move(dynamic.value), {}
        });
        graph_.total_file_bytes += bytes.size();

        const std::vector<GuestElfDependency> dependencies =
            graph_.objects[index].dynamic_info.dependencies;
        for (const GuestElfDependency& dependency : dependencies) {
            auto dependency_bytes = read_dependency(dependency.name);
            if (!dependency_bytes.ok()) {
                return EngineResult<std::size_t>::failure(
                    dependency_bytes.error.code, dependency_bytes.error.message);
            }
            std::string resolved_path;
            bool found_path = false;
            for (const std::string& directory : options_.library_search_paths) {
                auto candidate = join_library_path(directory, dependency.name);
                if (!candidate.ok()) {
                    return EngineResult<std::size_t>::failure(
                        candidate.error.code, candidate.error.message);
                }
                auto probe = file_reader_.read_file(candidate.value, options_.maximum_object_bytes);
                if (probe.ok()) {
                    resolved_path = std::move(candidate.value);
                    found_path = true;
                    break;
                }
            }
            if (!found_path) {
                return EngineResult<std::size_t>::failure(
                    EngineErrorCode::InvalidState,
                    "Guest dependency disappeared while resolving " + dependency.name);
            }
            auto child = add_object(resolved_path, dependency_bytes.value, depth + 1U);
            if (!child.ok()) {
                return child;
            }
            graph_.objects[index].dependencies.push_back(child.value);
        }
        return EngineResult<std::size_t>::success(index);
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
