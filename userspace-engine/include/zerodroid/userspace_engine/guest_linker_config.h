#pragma once

#include "zerodroid/userspace_engine/guest_file_reader.h"
#include "zerodroid/userspace_engine/guest_property_reader.h"
#include "zerodroid/userspace_engine/guest_object_graph.h"

#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

enum class GuestLinkerSanitizerMode {
    None,
    Address,
    HardwareAddress
};

struct GuestLinkerConfig final {
    std::string section_name;
    std::string default_namespace{"default"};
    bool enable_target_sdk_version{false};
    std::uint32_t target_sdk_version{0U};
    std::vector<GuestLinkerNamespaceConfig> namespaces;
};

struct GuestLinkerConfigOptions final {
    // Android ARM64 uses "lib64"; this value is deliberately Guest-selected.
    std::string library_directory{"lib64"};
    // Selects the generated Bionic ASan namespace path lists explicitly.
    // Address mode does not silently fall back to non-ASan paths.
    GuestLinkerSanitizerMode sanitizer_mode{GuestLinkerSanitizerMode::None};
    // Raw Guest ro.vndk.version property; empty or "current" expands to an empty suffix.
    std::string vndk_version;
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

    [[nodiscard]] GuestLinkerConfigParser with_vndk_version(std::string version) const;

    [[nodiscard]] EngineResult<GuestLinkerConfig> parse_for_executable(
        const std::string& contents,
        const std::string& executable_path,
        std::uint32_t target_sdk_version = 0U) const;

    [[nodiscard]] EngineResult<GuestLinkerConfig> parse_section(
        const std::string& contents,
        const std::string& section_name,
        std::uint32_t target_sdk_version = 0U) const;

private:
    GuestLinkerConfigOptions options_;
};

[[nodiscard]] EngineResult<GuestLinkerConfig> load_guest_linker_config(
    const GuestFileReader& reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    std::size_t maximum_config_bytes = 1024U * 1024U,
    const std::string& config_path = "/linkerconfig/ld.config.txt",
    std::uint32_t platform_api_level = 0U,
    std::size_t maximum_version_bytes = 64U);

[[nodiscard]] EngineResult<GuestLinkerConfig> load_guest_linker_config(
    const GuestFileReader& reader,
    const GuestPropertyReader& property_reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    std::size_t maximum_config_bytes = 1024U * 1024U,
    const std::string& config_path = "/linkerconfig/ld.config.txt",
    std::uint32_t platform_api_level = 0U,
    std::size_t maximum_version_bytes = 64U);

[[nodiscard]] EngineResult<GuestObjectGraphOptions> load_guest_object_graph_options(
    const GuestFileReader& reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    GuestObjectGraphOptions base_options = {},
    std::size_t maximum_config_bytes = 1024U * 1024U,
    const std::string& config_path = "/linkerconfig/ld.config.txt",
    std::uint32_t platform_api_level = 0U,
    std::size_t maximum_version_bytes = 64U);

[[nodiscard]] EngineResult<GuestObjectGraphOptions> load_guest_object_graph_options(
    const GuestFileReader& reader,
    const GuestPropertyReader& property_reader,
    const std::string& executable_path,
    const GuestLinkerConfigParser& parser,
    GuestObjectGraphOptions base_options = {},
    std::size_t maximum_config_bytes = 1024U * 1024U,
    const std::string& config_path = "/linkerconfig/ld.config.txt",
    std::uint32_t platform_api_level = 0U,
    std::size_t maximum_version_bytes = 64U);

}  // namespace zerodroid::userspace
