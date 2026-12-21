#include "zerodroid/userspace_engine/guest_linker.h"

#include <algorithm>
#include <elf.h>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace zerodroid::userspace {
namespace {

bool add_overflow(std::uint64_t left, std::uint64_t right, std::uint64_t& output) noexcept {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        return true;
    }
    output = left + right;
    return false;
}

bool multiply_overflow(
    std::uint64_t left,
    std::uint64_t right,
    std::uint64_t& output) noexcept {
    if (left != 0U && right > std::numeric_limits<std::uint64_t>::max() / left) {
        return true;
    }
    output = left * right;
    return false;
}

bool add_signed(
    std::uint64_t base,
    std::int64_t addend,
    std::uint64_t& output) noexcept {
    if (addend >= 0) {
        return !add_overflow(base, static_cast<std::uint64_t>(addend), output);
    }
    const std::uint64_t magnitude =
        static_cast<std::uint64_t>(-(addend + 1)) + 1U;
    if (magnitude > base) {
        return false;
    }
    output = base - magnitude;
    return true;
}

bool mapped_range(
    const LoadedGuestElf& image,
    std::uint64_t address,
    std::uint64_t size) noexcept {
    const std::uint64_t begin = image.memory.guest_base();
    std::uint64_t end = 0U;
    if (!image.memory.valid() ||
        add_overflow(begin, image.memory.size(), end) ||
        address < begin || address > end) {
        return false;
    }
    return size <= end - address;
}

bool runtime_address(
    const LoadedGuestElf& image,
    std::uint64_t virtual_address,
    std::uint64_t& output) noexcept {
    return !add_overflow(
        static_cast<std::uint64_t>(image.load_bias), virtual_address, output);
}

bool readable_range(
    const LoadedGuestElf& image,
    std::uint64_t address,
    std::uint64_t size) noexcept {
    if (address < image.load_bias) {
        return false;
    }
    const std::uint64_t virtual_address = address - image.load_bias;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_LOAD ||
            !has_protection(segment.protection, GuestMemoryProtection::Read)) {
            continue;
        }
        std::uint64_t segment_end = 0U;
        if (add_overflow(segment.virtual_address, segment.memory_size, segment_end)) {
            return false;
        }
        if (virtual_address >= segment.virtual_address &&
            virtual_address <= segment_end &&
            size <= segment_end - virtual_address) {
            return true;
        }
    }
    return false;
}

bool writable_range(
    const LoadedGuestElf& image,
    std::uint64_t address,
    std::uint64_t size) noexcept {
    const std::uint64_t bias = image.load_bias;
    if (address < bias) {
        return false;
    }
    const std::uint64_t virtual_address = address - bias;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_LOAD ||
            !has_protection(segment.protection, GuestMemoryProtection::Write)) {
            continue;
        }
        std::uint64_t segment_end = 0U;
        if (add_overflow(segment.virtual_address, segment.memory_size, segment_end)) {
            return false;
        }
        if (virtual_address >= segment.virtual_address &&
            virtual_address <= segment_end &&
            size <= segment_end - virtual_address) {
            return true;
        }
    }
    return false;
}

EngineError read_guest(
    const LoadedGuestElf& image,
    std::uint64_t address,
    void* destination,
    std::size_t size) {
    if (!mapped_range(image, address, size) ||
        !readable_range(image, address, size)) {
        return {EngineErrorCode::InvalidArgument,
                "dynamic ELF address is outside readable PT_LOAD memory"};
    }
    const std::uint64_t offset = address - image.memory.guest_base();
    if (offset > std::numeric_limits<std::size_t>::max()) {
        return {EngineErrorCode::InvalidArgument, "dynamic ELF offset exceeds host size"};
    }
    return image.memory.read(static_cast<std::size_t>(offset), destination, size);
}

EngineResult<std::string> read_string(
    const LoadedGuestElf& image,
    std::uint64_t table,
    std::uint64_t table_size,
    std::uint64_t index) {
    if (index >= table_size || !mapped_range(image, table, table_size)) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument,
            "dynamic string-table index or range is out of bounds");
    }
    std::uint64_t string_address = 0U;
    if (add_overflow(table, index, string_address)) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument, "dynamic string address overflows");
    }

    std::string value;
    const std::uint64_t maximum = table_size - index;
    for (std::uint64_t offset = 0U; offset < maximum; ++offset) {
        std::uint64_t address = 0U;
        if (add_overflow(string_address, offset, address)) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::InvalidArgument, "dynamic string address overflows");
        }
        char character = '\\0';
        const EngineError error = read_guest(image, address, &character, 1U);
        if (!error.ok()) {
            return EngineResult<std::string>::failure(error.code, error.message);
        }
        if (character == '\\0') {
            return EngineResult<std::string>::success(std::move(value));
        }
        value.push_back(character);
    }
    return EngineResult<std::string>::failure(
        EngineErrorCode::InvalidArgument, "unterminated dynamic string");
}

struct PendingRelocation final {
    std::size_t offset{0U};
    std::uint64_t value{0U};
};

}  // namespace

GuestLinker::GuestLinker(GuestLinkerOptions options)
    : options_(options) {}

EngineResult<GuestElfDynamicInfo> GuestLinker::inspect(
    const LoadedGuestElf& image) const {
    if (!image.memory.valid() ||
        image.image_begin != image.memory.guest_base() ||
        image.image_end < image.image_begin ||
        image.image_end - image.image_begin != image.memory.size()) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "invalid loaded ELF mapping");
    }

    std::uint64_t dynamic_address = 0U;
    std::uint64_t dynamic_size = 0U;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_DYNAMIC) {
            continue;
        }
        if (!runtime_address(image, segment.virtual_address, dynamic_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "PT_DYNAMIC address overflows");
        }
        dynamic_size = segment.memory_size;
        break;
    }
    if (dynamic_size == 0U) {
        return EngineResult<GuestElfDynamicInfo>::success({});
    }
    if (dynamic_size % sizeof(Elf64_Dyn) != 0U ||
        !mapped_range(image, dynamic_address, dynamic_size)) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "PT_DYNAMIC range is invalid");
    }

    GuestElfDynamicInfo info{};
    std::vector<std::uint64_t> needed_offsets;
    bool terminated = false;
    bool has_rel = false;
    bool has_rel_size = false;
    bool has_rel_entry = false;
    bool has_relr = false;
    bool has_android_rel = false;
    bool has_android_rela = false;
    const std::size_t count = static_cast<std::size_t>(
        dynamic_size / sizeof(Elf64_Dyn));
    if (count > options_.maximum_dynamic_entries) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::ResourceExhausted, "PT_DYNAMIC exceeds entry limit");
    }

    for (std::size_t index = 0U; index < count; ++index) {
        std::uint64_t entry_address = 0U;
        std::uint64_t entry_offset = 0U;
        if (multiply_overflow(index, sizeof(Elf64_Dyn), entry_offset) ||
            add_overflow(dynamic_address, entry_offset, entry_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "PT_DYNAMIC entry address overflows");
        }
        Elf64_Dyn entry{};
        const EngineError error = read_guest(
            image, entry_address, &entry, sizeof(entry));
        if (!error.ok()) {
            return EngineResult<GuestElfDynamicInfo>::failure(error.code, error.message);
        }
        if (entry.d_tag == DT_NULL) {
            terminated = true;
            break;
        }
        switch (entry.d_tag) {
            case DT_NEEDED:
                if (needed_offsets.size() >= options_.maximum_dependencies) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::ResourceExhausted,
                        "DT_NEEDED count exceeds limit");
                }
                needed_offsets.push_back(entry.d_un.d_val);
                break;
            case DT_STRTAB: info.string_table = entry.d_un.d_ptr; break;
            case DT_STRSZ: info.string_table_size = entry.d_un.d_val; break;
            case DT_SYMTAB: info.symbol_table = entry.d_un.d_ptr; break;
            case DT_SYMENT: info.symbol_entry_size = entry.d_un.d_val; break;
            case DT_HASH: info.sysv_hash = entry.d_un.d_ptr; break;
            case DT_RELA: info.rela_table = entry.d_un.d_ptr; break;
            case DT_RELASZ: info.rela_size = entry.d_un.d_val; break;
            case DT_RELAENT: info.rela_entry_size = entry.d_un.d_val; break;
            case DT_JMPREL: info.jump_relocation_table = entry.d_un.d_ptr; break;
            case DT_PLTRELSZ: info.jump_relocation_size = entry.d_un.d_val; break;
            case DT_PLTREL: info.jump_relocation_kind = entry.d_un.d_val; break;
            case DT_REL: has_rel = true; break;
            case DT_RELSZ: has_rel_size = true; break;
            case DT_RELENT: has_rel_entry = true; break;
#ifdef DT_RELR
            case DT_RELR: has_relr = true; break;
#endif
#ifdef DT_RELRSZ
            case DT_RELRSZ: has_relr = true; break;
#endif
#ifdef DT_RELRENT
            case DT_RELRENT: has_relr = true; break;
#endif
            default:
                if (static_cast<std::uint64_t>(entry.d_tag) == 0x6000000fULL ||
                    static_cast<std::uint64_t>(entry.d_tag) == 0x60000010ULL) {
                    has_android_rel = true;
                }
                if (static_cast<std::uint64_t>(entry.d_tag) == 0x60000011ULL ||
                    static_cast<std::uint64_t>(entry.d_tag) == 0x60000012ULL) {
                    has_android_rela = true;
                }
                break;
        }
    }
    if (!terminated) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "PT_DYNAMIC has no DT_NULL terminator");
    }
    if (has_rel || has_rel_size || has_rel_entry || has_relr ||
        has_android_rel || has_android_rela) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument,
            "DT_REL, DT_RELR and Android packed relocations are not supported");
    }

    if (!needed_offsets.empty()) {
        if (info.string_table == 0U || info.string_table_size == 0U) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument,
                "DT_NEEDED requires a valid DT_STRTAB");
        }
        std::uint64_t string_address = 0U;
        if (!runtime_address(image, info.string_table, string_address) ||
            !mapped_range(image, string_address, info.string_table_size)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_STRTAB range is invalid");
        }
        for (const std::uint64_t offset : needed_offsets) {
            auto name = read_string(
                image, string_address, info.string_table_size, offset);
            if (!name.ok() || name.value.empty()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "invalid DT_NEEDED library name");
            }
            info.dependencies.push_back({std::move(name.value)});
        }
    }

    if ((info.rela_size == 0U) != (info.rela_table == 0U) ||
        (info.rela_size != 0U &&
         (info.rela_entry_size != sizeof(Elf64_Rela) ||
          info.rela_size % sizeof(Elf64_Rela) != 0U))) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "invalid or incomplete DT_RELA metadata");
    }
    if ((info.jump_relocation_size == 0U) !=
            (info.jump_relocation_table == 0U) ||
        (info.jump_relocation_size != 0U &&
         (info.jump_relocation_kind != DT_RELA ||
          info.jump_relocation_size % sizeof(Elf64_Rela) != 0U))) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument,
            "invalid or incomplete PLT relocation metadata");
    }

    std::uint64_t relocation_count = 0U;
    if (add_overflow(
            info.rela_size / sizeof(Elf64_Rela),
            info.jump_relocation_size / sizeof(Elf64_Rela),
            relocation_count) ||
        relocation_count > options_.maximum_relocations) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::ResourceExhausted, "ELF relocation count exceeds limit");
    }
    return EngineResult<GuestElfDynamicInfo>::success(std::move(info));
}

EngineError GuestLinker::relocate(
    LoadedGuestElf& image,
    const GuestSymbolResolver& resolver) const {
    auto dynamic = inspect(image);
    if (!dynamic.ok()) {
        return dynamic.error;
    }
    const GuestElfDynamicInfo& info = dynamic.value;
    if (info.rela_size == 0U && info.jump_relocation_size == 0U) {
        return EngineError::success();
    }

    std::uint64_t symbol_count = 0U;
    if (info.sysv_hash != 0U) {
        std::uint64_t hash_address = 0U;
        if (!runtime_address(image, info.sysv_hash, hash_address)) {
            return {EngineErrorCode::InvalidArgument, "DT_HASH address overflows"};
        }
        std::uint32_t hash_header[2] = {0U, 0U};
        EngineError error = read_guest(
            image, hash_address, hash_header, sizeof(hash_header));
        if (!error.ok()) {
            return error;
        }
        std::uint64_t word_count = 0U;
        std::uint64_t hash_words_bytes = 0U;
        std::uint64_t hash_bytes = 0U;
        if (add_overflow(hash_header[0], hash_header[1], word_count) ||
            multiply_overflow(word_count, sizeof(std::uint32_t), hash_words_bytes) ||
            add_overflow(2U * sizeof(std::uint32_t), hash_words_bytes, hash_bytes) ||
            !mapped_range(image, hash_address, hash_bytes)) {
            return {EngineErrorCode::InvalidArgument, "DT_HASH table is out of bounds"};
        }
        symbol_count = hash_header[1];
    }

    std::vector<PendingRelocation> pending;
    const auto collect_table = [&](std::uint64_t table, std::uint64_t bytes) -> EngineError {
        if (bytes == 0U) {
            return EngineError::success();
        }
        std::uint64_t address = 0U;
        if (!runtime_address(image, table, address) ||
            !mapped_range(image, address, bytes)) {
            return {EngineErrorCode::InvalidArgument, "RELA table is outside loaded image"};
        }

        const std::size_t count = static_cast<std::size_t>(bytes / sizeof(Elf64_Rela));
        for (std::size_t index = 0U; index < count; ++index) {
            std::uint64_t entry_offset = 0U;
            std::uint64_t entry_address = 0U;
            if (multiply_overflow(index, sizeof(Elf64_Rela), entry_offset) ||
                add_overflow(address, entry_offset, entry_address)) {
                return {EngineErrorCode::InvalidArgument, "RELA entry address overflows"};
            }
            Elf64_Rela relocation{};
            EngineError error = read_guest(
                image, entry_address, &relocation, sizeof(relocation));
            if (!error.ok()) {
                return error;
            }

            const std::uint32_t type = ELF64_R_TYPE(relocation.r_info);
            const std::uint32_t symbol_index = ELF64_R_SYM(relocation.r_info);
            std::uint64_t target = 0U;
            if (!runtime_address(image, relocation.r_offset, target) ||
                !writable_range(image, target, sizeof(std::uint64_t)) ||
                !mapped_range(image, target, sizeof(std::uint64_t))) {
                return {EngineErrorCode::InvalidArgument,
                        "relocation target is not in a writable PT_LOAD segment"};
            }

            std::uint64_t value = 0U;
            if (type == R_AARCH64_RELATIVE) {
                if (symbol_index != 0U) {
                    return {EngineErrorCode::InvalidArgument,
                            "R_AARCH64_RELATIVE must have symbol index zero"};
                }
                if (!add_signed(
                        static_cast<std::uint64_t>(image.load_bias),
                        relocation.r_addend, value)) {
                    return {EngineErrorCode::InvalidArgument,
                            "R_AARCH64_RELATIVE result overflows address space"};
                }
            } else if (type == R_AARCH64_ABS64 ||
                       type == R_AARCH64_GLOB_DAT ||
                       type == R_AARCH64_JUMP_SLOT) {
                if (!resolver || info.symbol_table == 0U ||
                    info.symbol_entry_size != sizeof(Elf64_Sym) ||
                    info.string_table == 0U || info.string_table_size == 0U ||
                    info.sysv_hash == 0U || symbol_index >= symbol_count) {
                    return {EngineErrorCode::InvalidArgument,
                            "symbol relocation lacks valid SYMTAB/STRTAB/DT_HASH bounds"};
                }

                std::uint64_t symbol_offset = 0U;
                std::uint64_t symbol_virtual_address = 0U;
                std::uint64_t symbol_address = 0U;
                if (multiply_overflow(
                        symbol_index, sizeof(Elf64_Sym), symbol_offset) ||
                    add_overflow(info.symbol_table, symbol_offset, symbol_virtual_address) ||
                    !runtime_address(image, symbol_virtual_address, symbol_address) ||
                    !mapped_range(image, symbol_address, sizeof(Elf64_Sym))) {
                    return {EngineErrorCode::InvalidArgument,
                            "dynamic symbol entry is outside loaded image"};
                }

                Elf64_Sym symbol{};
                error = read_guest(image, symbol_address, &symbol, sizeof(symbol));
                if (!error.ok()) {
                    return error;
                }
                std::uint64_t string_address = 0U;
                if (!runtime_address(image, info.string_table, string_address)) {
                    return {EngineErrorCode::InvalidArgument,
                            "DT_STRTAB address overflows"};
                }
                auto name = read_string(
                    image, string_address, info.string_table_size, symbol.st_name);
                if (!name.ok()) {
                    return name.error;
                }

                auto resolved = resolver(
                    name.value,
                    ELF64_ST_BIND(symbol.st_info),
                    ELF64_ST_TYPE(symbol.st_info));
                if (!resolved.ok()) {
                    if (ELF64_ST_BIND(symbol.st_info) != STB_WEAK) {
                        return resolved.error;
                    }
                    if (!add_signed(0U, relocation.r_addend, value)) {
                        return {EngineErrorCode::InvalidArgument,
                                "weak symbol relocation addend is invalid"};
                    }
                } else if (!add_signed(
                               static_cast<std::uint64_t>(resolved.value.address),
                               relocation.r_addend,
                               value)) {
                    return {EngineErrorCode::InvalidArgument,
                            "resolved symbol relocation result overflows"};
                }
            } else {
                return {EngineErrorCode::InvalidArgument,
                        "unsupported AArch64 relocation type " + std::to_string(type)};
            }

            const std::uint64_t target_offset = target - image.memory.guest_base();
            if (target_offset > std::numeric_limits<std::size_t>::max()) {
                return {EngineErrorCode::InvalidArgument,
                        "relocation target offset exceeds host size"};
            }
            pending.push_back(PendingRelocation{
                static_cast<std::size_t>(target_offset), value});
        }
        return EngineError::success();
    };

    EngineError result = collect_table(info.rela_table, info.rela_size);
    if (!result.ok()) {
        return result;
    }
    result = collect_table(info.jump_relocation_table, info.jump_relocation_size);
    if (!result.ok()) {
        return result;
    }

    std::sort(
        pending.begin(),
        pending.end(),
        [](const PendingRelocation& left, const PendingRelocation& right) {
            return left.offset < right.offset;
        });
    for (std::size_t index = 1U; index < pending.size(); ++index) {
        const std::uint64_t previous_end =
            static_cast<std::uint64_t>(pending[index - 1U].offset) +
            sizeof(std::uint64_t);
        if (static_cast<std::uint64_t>(pending[index].offset) < previous_end) {
            return {EngineErrorCode::InvalidArgument,
                    "overlapping relocation targets are rejected"};
        }
    }

    for (const PendingRelocation& relocation : pending) {
        const EngineError error = image.memory.write(
            relocation.offset, &relocation.value, sizeof(relocation.value));
        if (!error.ok()) {
            return error;
        }
    }
    return EngineError::success();
}

}  // namespace zerodroid::userspace
