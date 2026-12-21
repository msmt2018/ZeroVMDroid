#include "zerodroid/userspace_engine/guest_linker.h"

#include <elf.h>
#include <limits>
#include <string>
#include <vector>

namespace zerodroid::userspace {
namespace {

bool add_overflow(std::uint64_t left, std::uint64_t right, std::uint64_t& output) {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        return true;
    }
    output = left + right;
    return false;
}

bool mapped_range(const LoadedGuestElf& image, std::uint64_t address, std::uint64_t size) {
    if (address < image.image_begin || address > image.image_end) {
        return false;
    }
    return size <= image.image_end - address;
}

bool writable_range(const LoadedGuestElf& image, std::uint64_t address, std::uint64_t size) {
    const std::uint64_t bias = image.load_bias;
    if (address < bias) {
        return false;
    }
    const std::uint64_t virtual_address = address - bias;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (has_protection(segment.protection, GuestMemoryProtection::Write) &&
            virtual_address >= segment.virtual_address &&
            virtual_address <= segment.virtual_address + segment.memory_size &&
            size <= segment.virtual_address + segment.memory_size - virtual_address) {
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
    if (!mapped_range(image, address, size)) {
        return {EngineErrorCode::InvalidArgument, "dynamic ELF address is outside loaded image"};
    }
    const std::size_t offset = static_cast<std::size_t>(address - image.memory.guest_base());
    return image.memory.read(offset, destination, size);
}

EngineResult<std::string> read_string(
    const LoadedGuestElf& image,
    std::uint64_t table,
    std::uint64_t table_size,
    std::uint64_t index) {
    if (index >= table_size || !mapped_range(image, table, table_size)) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument, "dynamic string-table index is out of bounds");
    }
    std::string value;
    const std::uint64_t maximum = table_size - index;
    for (std::uint64_t offset = 0U; offset < maximum; ++offset) {
        char character = '\0';
        const EngineError error = read_guest(image, table + index + offset, &character, 1U);
        if (!error.ok()) {
            return EngineResult<std::string>::failure(error.code, error.message);
        }
        if (character == '\0') {
            return EngineResult<std::string>::success(std::move(value));
        }
        value.push_back(character);
    }
    return EngineResult<std::string>::failure(
        EngineErrorCode::InvalidArgument, "unterminated dynamic string");
}

}  // namespace

GuestLinker::GuestLinker(GuestLinkerOptions options)
    : options_(options) {}

EngineResult<GuestElfDynamicInfo> GuestLinker::inspect(
    const LoadedGuestElf& image) const {
    if (!image.memory.valid() || image.image_begin != image.memory.guest_base() ||
        image.image_end < image.image_begin) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "invalid loaded ELF mapping");
    }

    std::uint64_t dynamic_address = 0U;
    std::uint64_t dynamic_size = 0U;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type == PT_DYNAMIC) {
            dynamic_address = static_cast<std::uint64_t>(image.load_bias) +
                segment.virtual_address;
            dynamic_size = segment.memory_size;
            break;
        }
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
    const std::size_t count = static_cast<std::size_t>(
        dynamic_size / sizeof(Elf64_Dyn));
    if (count > options_.maximum_dynamic_entries) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::ResourceExhausted, "PT_DYNAMIC exceeds entry limit");
    }

    for (std::size_t index = 0U; index < count; ++index) {
        Elf64_Dyn entry{};
        const EngineError error = read_guest(
            image,
            dynamic_address + index * sizeof(Elf64_Dyn),
            &entry,
            sizeof(entry));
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
                        EngineErrorCode::ResourceExhausted, "DT_NEEDED count exceeds limit");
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
            default: break;
        }
    }
    if (!terminated) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "PT_DYNAMIC has no DT_NULL terminator");
    }

    if (!needed_offsets.empty()) {
        if (info.string_table == 0U || info.string_table_size == 0U) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_NEEDED requires a valid DT_STRTAB");
        }
        const std::uint64_t string_address =
            static_cast<std::uint64_t>(image.load_bias) + info.string_table;
        for (const std::uint64_t offset : needed_offsets) {
            auto name = read_string(image, string_address, info.string_table_size, offset);
            if (!name.ok() || name.value.empty()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "invalid DT_NEEDED library name");
            }
            info.dependencies.push_back({std::move(name.value)});
        }
    }
    if (info.rela_size != 0U &&
        (info.rela_entry_size != sizeof(Elf64_Rela) ||
         info.rela_size % sizeof(Elf64_Rela) != 0U)) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "invalid DT_RELA metadata");
    }
    if (info.jump_relocation_size != 0U &&
        (info.jump_relocation_kind != DT_RELA ||
         info.jump_relocation_size % sizeof(Elf64_Rela) != 0U)) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "only RELA PLT relocations are supported");
    }
    if (info.rela_size / sizeof(Elf64_Rela) +
            info.jump_relocation_size / sizeof(Elf64_Rela) >
        options_.maximum_relocations) {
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
    if (dynamic.value.rela_size == 0U &&
        dynamic.value.jump_relocation_size == 0U) {
        return EngineError::success();
    }
    const GuestElfDynamicInfo& info = dynamic.value;
    const bool has_symbol_relocations =
        info.jump_relocation_size != 0U;
    if (has_symbol_relocations &&
        (info.symbol_table == 0U || info.symbol_entry_size != sizeof(Elf64_Sym) ||
         info.string_table == 0U || info.string_table_size == 0U ||
         info.sysv_hash == 0U)) {
        return {EngineErrorCode::InvalidArgument,
                "symbol relocations require SYMTAB, STRTAB and bounded DT_HASH metadata"};
    }

    std::uint64_t symbol_count = 0U;
    if (info.sysv_hash != 0U) {
        const std::uint64_t hash_address =
            static_cast<std::uint64_t>(image.load_bias) + info.sysv_hash;
        std::uint32_t hash_header[2] = {0U, 0U};
        EngineError error = read_guest(image, hash_address, hash_header, sizeof(hash_header));
        if (!error.ok()) {
            return error;
        }
        symbol_count = hash_header[1];
        const std::uint64_t hash_bytes =
            2U * sizeof(std::uint32_t) +
            static_cast<std::uint64_t>(hash_header[0] + hash_header[1]) *
                sizeof(std::uint32_t);
        if (!mapped_range(image, hash_address, hash_bytes)) {
            return {EngineErrorCode::InvalidArgument, "DT_HASH table is out of bounds"};
        }
    }

    const auto apply_table = [&](std::uint64_t table, std::uint64_t bytes) -> EngineError {
        if (bytes == 0U) {
            return EngineError::success();
        }
        const std::uint64_t address =
            static_cast<std::uint64_t>(image.load_bias) + table;
        if (!mapped_range(image, address, bytes)) {
            return {EngineErrorCode::InvalidArgument, "RELA table is outside loaded image"};
        }
        const std::size_t count = static_cast<std::size_t>(bytes / sizeof(Elf64_Rela));
        for (std::size_t index = 0U; index < count; ++index) {
            Elf64_Rela relocation{};
            EngineError error = read_guest(
                image, address + index * sizeof(Elf64_Rela),
                &relocation, sizeof(relocation));
            if (!error.ok()) {
                return error;
            }
            const std::uint32_t type = ELF64_R_TYPE(relocation.r_info);
            const std::uint32_t symbol_index = ELF64_R_SYM(relocation.r_info);
            const std::uint64_t target =
                static_cast<std::uint64_t>(image.load_bias) + relocation.r_offset;
            if (!writable_range(image, target, sizeof(std::uint64_t))) {
                return {EngineErrorCode::InvalidArgument,
                        "relocation target is not in a writable PT_LOAD segment"};
            }

            std::uint64_t value = 0U;
            if (type == R_AARCH64_RELATIVE) {
                if (symbol_index != 0U) {
                    return {EngineErrorCode::InvalidArgument,
                            "R_AARCH64_RELATIVE must have symbol index zero"};
                }
                value = static_cast<std::uint64_t>(image.load_bias) +
                    static_cast<std::uint64_t>(relocation.r_addend);
            } else if (type == R_AARCH64_ABS64 ||
                       type == R_AARCH64_GLOB_DAT ||
                       type == R_AARCH64_JUMP_SLOT) {
                if (!resolver || symbol_index >= symbol_count) {
                    return {EngineErrorCode::InvalidArgument,
                            "symbol relocation has no valid bounded symbol resolver"};
                }
                const std::uint64_t symbol_address =
                    static_cast<std::uint64_t>(image.load_bias) + info.symbol_table +
                    static_cast<std::uint64_t>(symbol_index) * sizeof(Elf64_Sym);
                Elf64_Sym symbol{};
                error = read_guest(image, symbol_address, &symbol, sizeof(symbol));
                if (!error.ok()) {
                    return error;
                }
                auto name = read_string(
                    image,
                    static_cast<std::uint64_t>(image.load_bias) + info.string_table,
                    info.string_table_size,
                    symbol.st_name);
                if (!name.ok()) {
                    return name.error;
                }
                auto resolved = resolver(
                    name.value,
                    ELF64_ST_BIND(symbol.st_info),
                    ELF64_ST_TYPE(symbol.st_info));
                if (!resolved.ok()) {
                    if (ELF64_ST_BIND(symbol.st_info) == STB_WEAK) {
                        value = static_cast<std::uint64_t>(relocation.r_addend);
                    } else {
                        return resolved.error;
                    }
                } else {
                    value = static_cast<std::uint64_t>(resolved.value.address) +
                        static_cast<std::uint64_t>(relocation.r_addend);
                }
            } else {
                return {EngineErrorCode::InvalidArgument,
                        "unsupported AArch64 relocation type " + std::to_string(type)};
            }
            const std::size_t offset =
                static_cast<std::size_t>(target - image.memory.guest_base());
            error = image.memory.write(offset, &value, sizeof(value));
            if (!error.ok()) {
                return error;
            }
        }
        return EngineError::success();
    };

    EngineError result = apply_table(info.rela_table, info.rela_size);
    if (!result.ok()) {
        return result;
    }
    return apply_table(info.jump_relocation_table, info.jump_relocation_size);
}

}  // namespace zerodroid::userspace
