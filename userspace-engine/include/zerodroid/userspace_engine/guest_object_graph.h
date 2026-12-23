#pragma once

#include "zerodroid/userspace_engine/guest_elf_loader.h"
#include "zerodroid/userspace_engine/guest_file_reader.h"
#include "zerodroid/userspace_engine/guest_linker.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace zerodroid::userspace {

struct GuestLinkerNamespaceConfig final {
    std::string name;
    std::vector<std::string> search_paths;
    std::vector<std::string> linked_namespaces;
    // Per-target namespace export allowlists. Missing or empty entries deny access.
    std::map<std::string, std::vector<std::string>> linked_namespace_libraries;
    // Absolute roots allowed for expanded RPATH/RUNPATH directories. Empty uses search_paths.
    std::vector<std::string> permitted_paths;
    // Enforce Bionic-style library path accessibility when true.
    bool isolated{false};
    // Bionic allowed_libs / deprecated whitelisted policy; absent means unrestricted.
    bool has_allowed_libraries{false};
    std::vector<std::string> allowed_libraries;
    // Bionic visible controls android_get_exported_namespace() discovery.
    bool visible{false};
    // Targets whose link.<target>.allow_all_shared_libs property is true.
    std::vector<std::string> linked_namespaces_allow_all_shared_libraries;
};

struct GuestLoadedObject final {
    std::string path;
    LoadedGuestElf image;
    GuestElfDynamicInfo dynamic_info;
    std::vector<std::size_t> dependencies;
    std::string namespace_name;
    std::vector<std::size_t> visible_object_indices;
    // DT_NEEDED names through which this object is reachable from linked namespaces.
    std::vector<std::string> namespace_visible_names;
};

struct GuestObjectGraph final {
    std::vector<GuestLoadedObject> objects;
    std::vector<GuestLinkerNamespaceConfig> namespaces;
    std::size_t root_index{0U};
    std::size_t total_file_bytes{0U};
};

struct GuestObjectGraphOptions final {
    std::size_t maximum_objects{256U};
    std::size_t maximum_dependency_depth{32U};
    std::size_t maximum_object_bytes{256U * 1024U * 1024U};
    std::size_t maximum_total_file_bytes{1024U * 1024U * 1024U};
    std::string default_namespace{"default"};
    std::vector<GuestLinkerNamespaceConfig> namespaces;
    // Used only when namespaces is empty, preserving the original single-namespace API.
    std::vector<std::string> library_search_paths{
        "/system/lib64",
        "/system_ext/lib64",
        "/product/lib64",
        "/vendor/lib64"
    };
};

class GuestObjectGraphLoader final {
public:
    explicit GuestObjectGraphLoader(
        GuestObjectGraphOptions options = {},
        GuestElfLoadOptions elf_options = {},
        GuestLinkerOptions linker_options = {});

    [[nodiscard]] EngineResult<GuestObjectGraph> load(
        const std::string& root_path,
        const std::vector<std::uint8_t>& root_image,
        const GuestAddressSpace& address_space,
        const GuestFileReader& file_reader) const;

private:
    GuestObjectGraphOptions options_;
    GuestElfLoader elf_loader_;
    GuestLinker linker_;
};

}  // namespace zerodroid::userspace
