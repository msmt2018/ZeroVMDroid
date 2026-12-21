#pragma once

#include "zerodroid/userspace_engine/guest_elf_loader.h"
#include "zerodroid/userspace_engine/guest_file_reader.h"
#include "zerodroid/userspace_engine/guest_linker.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

struct GuestLoadedObject final {
    std::string path;
    LoadedGuestElf image;
    GuestElfDynamicInfo dynamic_info;
    std::vector<std::size_t> dependencies;
};

struct GuestObjectGraph final {
    std::vector<GuestLoadedObject> objects;
    std::size_t root_index{0U};
    std::size_t total_file_bytes{0U};
};

struct GuestObjectGraphOptions final {
    std::size_t maximum_objects{256U};
    std::size_t maximum_dependency_depth{32U};
    std::size_t maximum_object_bytes{256U * 1024U * 1024U};
    std::size_t maximum_total_file_bytes{1024U * 1024U * 1024U};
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
