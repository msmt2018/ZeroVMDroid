#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_elf_loader.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace zerodroid::userspace {

struct GuestLoadedObject;

struct GuestElfDependency final {
    std::string name;
};

struct GuestElfVersionDefinition final {
    std::uint16_t index{0U};
    std::uint16_t flags{0U};
    std::uint32_t hash{0U};
    std::string name;
};

struct GuestElfVersionRequirement final {
    std::uint16_t index{0U};
    std::uint16_t flags{0U};
    std::uint32_t hash{0U};
    std::string file;
    std::string name;
};

struct GuestElfDynamicInfo final {
    std::vector<GuestElfDependency> dependencies;
    std::string soname;
    std::string rpath;
    std::string runpath;
    std::uint64_t string_table{0U};
    std::uint64_t string_table_size{0U};
    std::uint64_t symbol_table{0U};
    std::uint64_t symbol_entry_size{0U};
    std::uint64_t sysv_hash{0U};
    std::uint64_t gnu_hash{0U};
    std::uint64_t symbol_count{0U};
    std::uint64_t relro_address{0U};
    std::uint64_t relro_size{0U};
    std::uint64_t symbol_version_table{0U};
    std::uint64_t version_definition_table{0U};
    std::uint64_t version_definition_count{0U};
    std::uint64_t version_requirement_table{0U};
    std::uint64_t version_requirement_count{0U};
    std::vector<std::uint16_t> symbol_version_indices;
    std::vector<GuestElfVersionDefinition> version_definitions;
    std::vector<GuestElfVersionRequirement> version_requirements;
    std::uint64_t rela_table{0U};
    std::uint64_t rela_size{0U};
    std::uint64_t rela_entry_size{0U};
    std::uint64_t jump_relocation_table{0U};
    std::uint64_t jump_relocation_size{0U};
    std::uint64_t jump_relocation_kind{0U};
};

struct GuestResolvedSymbol final {
    std::uintptr_t address{0U};
    bool weak{false};
};

using GuestSymbolResolver = std::function<EngineResult<GuestResolvedSymbol>(
    const std::string&,
    std::uint8_t,
    std::uint8_t,
    const std::string&,
    std::uint32_t,
    bool)>;

struct GuestLinkerOptions final {
    std::size_t maximum_dynamic_entries{16384U};
    std::size_t maximum_dependencies{4096U};
    std::size_t maximum_relocations{1U << 20U};
    std::size_t maximum_symbols{1U << 20U};
};

class GuestLinker final {
public:
    explicit GuestLinker(GuestLinkerOptions options = {});

    [[nodiscard]] EngineResult<GuestElfDynamicInfo> inspect(
        const LoadedGuestElf& image) const;

    [[nodiscard]] EngineError relocate(
        LoadedGuestElf& image,
        const GuestSymbolResolver& resolver = {}) const;

    [[nodiscard]] EngineResult<GuestResolvedSymbol> resolve_symbol(
        const std::vector<GuestLoadedObject>& scope,
        const std::string& name,
        std::uint8_t requested_binding,
        std::uint8_t requested_type,
        const std::string& requested_version = {},
        std::uint32_t requested_version_hash = 0U) const;

    [[nodiscard]] EngineResult<GuestResolvedSymbol> resolve_symbol(
        const std::vector<const GuestLoadedObject*>& scope,
        const std::string& name,
        std::uint8_t requested_binding,
        std::uint8_t requested_type,
        const std::string& requested_version = {},
        std::uint32_t requested_version_hash = 0U) const;

private:
    GuestLinkerOptions options_;
};

}  // namespace zerodroid::userspace
