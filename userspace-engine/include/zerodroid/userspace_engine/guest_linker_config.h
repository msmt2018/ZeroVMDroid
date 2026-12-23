#pragma once

#include "zerodroid/userspace_engine/guest_object_graph.h"

#include <string>
#include <vector>

namespace zerodroid::userspace {

struct GuestLinkerConfig final {
    std::string section_name;
    std::string default_namespace{"default"};
    std::vector<GuestLinkerNamespaceConfig> namespaces;
};

struct GuestLinkerConfigOptions final {
    // Android ARM64 uses "lib64"; this value is deliberately Guest-selected.
    std::string library_directory{"lib64"};
    std::size_t maximum_config_bytes{1024U * 1024U};
    std::size_t maximum_lines{16384U};
    std::size_t maximum_properties{4096U};
    std::size_t maximum_namespaces{64U};
};

// Parses the generated Bionic ld.config.txt format, not linker.config.json/pb.
[[nodiscard]] EngineResult<GuestObjectGraphOptions> make_guest_object_graph_options(
    const GuestLinkerConfig& config,
    GuestObjectGraphOptions base_options = {});

class GuestLinkerConfigParser final {
public:
    explicit GuestLinkerConfigParser(GuestLinkerConfigOptions options = {});

    [[nodiscard]] EngineResult<GuestLinkerConfig> parse_for_executable(
        const std::string& contents,
        const std::string& executable_path) const;

    [[nodiscard]] EngineResult<GuestLinkerConfig> parse_section(
        const std::string& contents,
        const std::string& section_name) const;

private:
    GuestLinkerConfigOptions options_;
};

}  // namespace zerodroid::userspace
